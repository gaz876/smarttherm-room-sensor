/* Isolated loopback MQTT protected-start test, derived from the qualified
 * lifecycle fixture. Station and commissioning evidence is synthetic and
 * supplied only by the fixture supervisor. No production or LAN activation. */
#include "mosq_broker.h"
#include "mosquitto_plugin.h"
#include "room_mqtt_exchange.h"
#include "room_sensor_service.h"
#include "room_peer_binding.h"
#include "room_broker_start_gate.h"
#include "room_broker_sessions.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "esp_system.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "lwip/sockets.h"
#include "lwip/inet.h"
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <errno.h>

#define CHECK(x) do{if(!(x)){printf("MQTT_EXCHANGE_FAIL line=%d\n",__LINE__);fflush(stdout);abort();}}while(0)
enum {PORT=18883,BODY_CAP=127};
static const char request_topic[]="fixture/room/v1/request";
static const char reply_topic[]="fixture/room/v1/reply";
static const char fixture_password[]="synthetic-fixture-only";
static room_broker_sessions sessions;
static uint64_t native_closed[2];
static atomic_bool measurement_stop;
static atomic_uint reply_capture_ok,reply_capture_denied,reply_current_ok,reply_current_denied;
static room_handoff_idf channel=ROOM_HANDOFF_IDF_INITIALIZER;
static SemaphoreHandle_t measurement_stopped;
static TaskHandle_t broker_owner;
static SemaphoreHandle_t stopped,lock;
static room_broker_start_gate start_gate;
static room_broker_evidence evidence;
static uint64_t worker_generation;
static void enter(void);
static void leave(void);

static uint64_t now_ms(void){int64_t t=esp_timer_get_time();CHECK(t>=0);return (uint64_t)t/1000;}
/* All lifecycle operations and callback gates share the fixture mutex. */
static bool admitted(void){
    return room_broker_gate_admit(&start_gate,worker_generation,now_ms());
}
static int role(const char *id,const char *user){
    if(!id||!user||strcmp(id,user))return 0;
    if(!strcmp(id,"fixture-reader"))return 1;
    if(!strcmp(id,"fixture-sensor"))return 2;
    return 0;
}
static int authenticate(const char *id,const char *user,const char *pw,int len){
    CHECK(xTaskGetCurrentTaskHandle()==broker_owner);
    enter();
    bool ok=admitted()&&role(id,user)&&pw&&len==(int)sizeof fixture_password-1&&
        !memcmp(pw,fixture_password,sizeof fixture_password-1);
    leave();return ok?0:MOSQ_ERR_AUTH;
}
/* Caller holds the same mutex used for lifecycle and broker callbacks. */
static uint64_t live(unsigned who){return room_sessions_live(&sessions,worker_generation,who);}
static int authorize_locked(uint64_t session,const char *user,const char *id,const char *topic,
                     const void *payload,uint32_t len,uint8_t qos,bool retain,int access){
    CHECK(xTaskGetCurrentTaskHandle()==broker_owner);
    unsigned who=(unsigned)role(id,user);
    if(!who||!session||!topic||qos||retain)return MOSQ_ERR_ACL_DENIED;
    bool request=!strcmp(topic,request_topic),reply=!strcmp(topic,reply_topic);
    if(!request&&!reply)return MOSQ_ERR_ACL_DENIED;
    unsigned sender=request?1u:2u,receiver=request?2u:1u;
    if(access==MOSQ_ACL_SUBSCRIBE&&who==receiver&&!len){
        return room_sessions_bind(&sessions,worker_generation,who,session)?0:MOSQ_ERR_ACL_DENIED;
    }
    if(session!=live(who)||!payload||len!=(request?ROOM_EXCHANGE_REQUEST_SIZE:ROOM_EXCHANGE_REPLY_SIZE))return MOSQ_ERR_ACL_DENIED;
    if((access==MOSQ_ACL_WRITE&&who==sender)||(access==MOSQ_ACL_READ&&who==receiver))return 0;
    return MOSQ_ERR_ACL_DENIED;
}
static int authorize(uint64_t session,const char *user,const char *id,const char *topic,
                     const void *payload,uint32_t len,uint8_t qos,bool retain,int access){
    enter();
    int rc=admitted()?authorize_locked(session,user,id,topic,payload,len,qos,retain,access):MOSQ_ERR_ACL_DENIED;
    leave();return rc;
}
/* Trusted staging takes place outside the broker callback. The mutex protects
 * copied data, never a pointer to the measurement owner or receiver state. */
typedef struct {
    uint64_t serial,deadline;
    unsigned sender;
    uint64_t source,destination;
    size_t len;
    bool consumed,revoke_after_capture;
    room_handoff_id handoff;
    uint8_t bytes[ROOM_EXCHANGE_REPLY_SIZE];
} gate_state;
static gate_state gate;
static void enter(void){CHECK(xSemaphoreTake(lock,pdMS_TO_TICKS(1000))==pdTRUE);}
static void leave(void){CHECK(xSemaphoreGive(lock)==pdTRUE);}
/* Called synchronously by the native broker owner after clearing its
 * connection ID and before cleanup or disconnect can continue. No socket
 * operation, peer-supplied identity or broker reentry here. */
void room_mosq_session_closed(uint64_t id){
    CHECK(xTaskGetCurrentTaskHandle()==broker_owner);
    enter();
    unsigned who=live(1)==id?1u:live(2)==id?2u:0u;
    if(id&&who){
        uint64_t sid=live(2);
        CHECK(room_sessions_close(&sessions,worker_generation,who,id));
        if(sid)room_handoff_idf_close(&channel,sid);
        room_handoff_idf_invalidate(&channel);
        gate.consumed=true;gate.source=0;gate.destination=0;gate.deadline=0;
        native_closed[who-1]=id;
    }
    leave();
}
/* Fixture waits on a bounded deadline for actual native notification. */
static void wait_native_close(unsigned who,uint64_t id){
    uint64_t until=now_ms()+2000;
    for(;;){
        enter();
        bool done=native_closed[who-1]==id;
        if(done)CHECK(!live(who)&&gate.consumed&&!gate.source&&!gate.destination&&!gate.deadline);
        leave();
        if(done)return;
        CHECK(now_ms()<until);
        vTaskDelay(1);
    }
}
static void stage(unsigned sender,const void *p,size_t n,uint64_t deadline){
    CHECK((sender==1&&n==ROOM_EXCHANGE_REQUEST_SIZE)||(sender==2&&n==ROOM_EXCHANGE_REPLY_SIZE));
    enter();CHECK(admitted()&&gate.serial<UINT64_MAX&&now_ms()<deadline);
    gate.serial++;gate.deadline=deadline;gate.sender=sender;gate.source=live(sender);
    gate.destination=live(3u-sender);gate.len=n;gate.consumed=false;
    gate.handoff=(room_handoff_id){0};gate.revoke_after_capture=false;
    CHECK(gate.source&&gate.destination&&gate.source!=gate.destination);
    memcpy(gate.bytes,p,n);leave();
}
static void stage_reply(room_handoff_id id,const void *p,size_t n,uint64_t deadline,bool revoke){
    stage(2,p,n,deadline);enter();CHECK(id.session==gate.source&&id.serial);
    gate.handoff=id;gate.revoke_after_capture=revoke;leave();
}
static bool matches(uint64_t session,const void *p,uint32_t n){
    return gate.serial&&gate.source==session&&gate.source==live(gate.sender)&&
        gate.destination==live(3u-gate.sender)&&p&&gate.len==n&&
        now_ms()<gate.deadline&&!memcmp(gate.bytes,p,n);
}
bool room_mosq_capture_sample(uint64_t session,const void *p,uint32_t n,uint64_t stamp[6]){
    CHECK(xTaskGetCurrentTaskHandle()==broker_owner);enter();
    bool reply=gate.sender==2&&session==gate.source&&n==ROOM_EXCHANGE_REPLY_SIZE;
    bool ok=admitted()&&!gate.consumed&&matches(session,p,n);
    if(ok&&reply){
        uint64_t end=0;
        ok=room_handoff_idf_claim(&channel,gate.handoff,p,n,&end)&&end>=gate.deadline;
    }
    if(ok){gate.consumed=true;stamp[0]=3;stamp[1]=gate.source;stamp[2]=gate.destination;
        stamp[3]=gate.serial;stamp[4]=gate.deadline;stamp[5]=gate.len;}
    if(reply){
        if(ok){atomic_fetch_add(&reply_capture_ok,1);
            /* Test-only deterministic invalidation between the actual broker
             * capture and pre-packet callbacks. No network I/O here. */
            if(gate.revoke_after_capture)room_handoff_idf_invalidate(&channel);
        }else atomic_fetch_add(&reply_capture_denied,1);
    }
    leave();return ok;
}
bool room_mosq_sample_current(uint64_t session,const void *p,uint32_t n,const uint64_t stamp[6]){
    CHECK(xTaskGetCurrentTaskHandle()==broker_owner);enter();
    bool reply=gate.sender==2&&session==gate.source&&n==ROOM_EXCHANGE_REPLY_SIZE;
    bool ok=admitted()&&gate.consumed&&matches(session,p,n)&&stamp[0]==3&&stamp[1]==gate.source&&
        stamp[2]==gate.destination&&stamp[3]==gate.serial&&stamp[4]==gate.deadline&&stamp[5]==gate.len;
    if(ok&&reply)ok=room_handoff_idf_current(&channel,gate.handoff,p,n);
    if(reply){if(ok)atomic_fetch_add(&reply_current_ok,1);else atomic_fetch_add(&reply_current_denied,1);}
    leave();return ok;
}
/* This callback is first invoked inside the native broker loop, after
 * listener and mux initialization. Task creation alone is not readiness. */
static bool owner_stop(void){
    CHECK(xTaskGetCurrentTaskHandle()==broker_owner);
    enter();
    if(start_gate.life.phase==ROOM_BROKER_STARTING)
        (void)room_broker_gate_ready(&start_gate,worker_generation,now_ms());
    bool stop=room_broker_gate_should_stop(&start_gate,worker_generation,now_ms());
    leave();return stop;
}
static struct mosq_broker_config cfg={
    .host="127.0.0.1",.port=PORT,.handle_connect_cb=authenticate,.room_acl_cb=authorize,.room_stop_requested_cb=owner_stop
};
/* Persistent task: no deleted-task handle or asynchronous run flag.
 * A new run is released only after the previous run returned and retired. */
static void broker_task(void *unused){
    (void)unused;
    for(;;){
        CHECK(ulTaskNotifyTake(pdTRUE,portMAX_DELAY)==1);
        enter();uint64_t gen=worker_generation;
        CHECK(gen&&gen==start_gate.life.generation);
        bool invoke=start_gate.life.phase==ROOM_BROKER_STARTING&&
            !room_broker_gate_should_stop(&start_gate,gen,now_ms());
        CHECK(invoke||start_gate.life.phase==ROOM_BROKER_STOPPING);
        leave();
        int rc=invoke?mosq_broker_run(&cfg):MOSQ_ERR_SUCCESS;
        enter();
        bool normal=rc==MOSQ_ERR_SUCCESS&&start_gate.life.phase==ROOM_BROKER_STOPPING;
        CHECK(room_broker_gate_retired(&start_gate,gen,now_ms(),normal));
        CHECK(start_gate.life.phase==ROOM_BROKER_IDLE);
        if(!invoke)printf("MQTT_PROTECTED_START_SKIPPED_NATIVE generation=%llu\n",(unsigned long long)gen);
        leave();
        CHECK(xSemaphoreGive(stopped)==pdTRUE);
    }
}
/* All evidence mutations occur under the same mutex as broker callbacks.
 * Restoring evidence is not an implicit start and cannot release a worker. */
static void initialize_evidence(void){
    enter();uint64_t now=now_ms();
    CHECK(!room_broker_gate_start(&start_gate,now,now+4000));
    evidence=(room_broker_evidence){.revision=1,.policy_epoch=1,.station_epoch=1,
        .commissioned=true,.credentials_ready=false,.station_ready=true};
    CHECK(room_broker_gate_observe(&start_gate,evidence,now,now+4000));
    CHECK(!room_broker_gate_start(&start_gate,now,now+4000));
    evidence.revision++;evidence.credentials_ready=true;evidence.setup_active=true;
    CHECK(room_broker_gate_observe(&start_gate,evidence,now,now+4000));
    CHECK(!room_broker_gate_start(&start_gate,now,now+4000));
    evidence.revision++;evidence.setup_active=false;
    CHECK(room_broker_gate_observe(&start_gate,evidence,now,now+4000));
    CHECK(start_gate.life.phase==ROOM_BROKER_IDLE&&!admitted());
    leave();puts("MQTT_PROTECTED_START_INITIAL_DENIAL_OK");
}
static void start_broker(uint64_t expected){
    enter();uint64_t now=now_ms();
    CHECK(start_gate.life.phase==ROOM_BROKER_IDLE&&!live(1)&&!live(2));
    worker_generation=room_broker_gate_start(&start_gate,now,now+4000);
    CHECK(worker_generation==expected&&room_sessions_begin(&sessions,worker_generation));
    leave();xTaskNotifyGive(broker_owner);
    for(;;){
        enter();bool ready=admitted();
        CHECK(ready||start_gate.life.phase==ROOM_BROKER_STARTING);
        leave();if(ready)break;vTaskDelay(1);
    }
    printf("MQTT_BROKER_LIFECYCLE_READY generation=%llu\n",(unsigned long long)expected);
}
static void stop_broker(uint64_t expected){
    enter();uint64_t now=now_ms();
    CHECK(worker_generation==expected&&admitted());
    evidence.revision++;
    if(expected==1)evidence.station_ready=false;
    else evidence.policy_epoch++;
    now=now_ms();
    CHECK(room_broker_gate_observe(&start_gate,evidence,now,now+4000));
    CHECK(start_gate.life.phase==ROOM_BROKER_STOPPING&&!admitted());
    CHECK(room_broker_gate_should_stop(&start_gate,expected,now_ms()));
    uint64_t sid=live(2);
    if(sid)room_handoff_idf_close(&channel,sid);
    room_handoff_idf_invalidate(&channel);
    CHECK(room_sessions_end(&sessions,worker_generation));
    CHECK(!live(1)&&!live(2));
    gate.consumed=true;gate.source=0;gate.destination=0;gate.deadline=0;
    /* A fresh station association can be observed while retirement is pending.
     * Even with permission restored, the held lock prevents retirement and
     * the lifecycle must refuse a second start. */
    evidence.revision++;
    if(expected==1){evidence.station_ready=true;evidence.station_epoch++;}
    CHECK(room_broker_gate_observe(&start_gate,evidence,now_ms(),now+9000));
    CHECK(start_gate.permitted&&!admitted());
    uint64_t t=now_ms();
    CHECK(!room_broker_gate_start(&start_gate,t,t+4000));
    CHECK(room_broker_gate_stop(&start_gate,expected,now_ms(),now+9000)&&start_gate.life.deadline==now+4000);
    leave();
    printf("MQTT_PROTECTED_START_REVOKED_AND_RESTART_BLOCKED generation=%llu\n",(unsigned long long)expected);
    CHECK(xSemaphoreTake(stopped,pdMS_TO_TICKS(4000))==pdTRUE);
    enter();CHECK(start_gate.life.phase==ROOM_BROKER_IDLE&&!admitted()&&!live(1)&&!live(2));leave();
    printf("MQTT_BROKER_LIFECYCLE_RETIRED generation=%llu\n",(unsigned long long)expected);
}
static void cancel_before_entry(void){
    enter();uint64_t now=now_ms();
    CHECK(start_gate.life.phase==ROOM_BROKER_IDLE);
    worker_generation=room_broker_gate_start(&start_gate,now,now+4000);
    CHECK(worker_generation==3&&room_sessions_begin(&sessions,worker_generation));
    evidence.revision++;evidence.setup_active=true;
    CHECK(room_broker_gate_observe(&start_gate,evidence,now,now+4000));
    CHECK(start_gate.life.phase==ROOM_BROKER_STOPPING&&!admitted());
    CHECK(room_sessions_end(&sessions,worker_generation));
    evidence.revision++;evidence.setup_active=false;
    CHECK(room_broker_gate_observe(&start_gate,evidence,now_ms(),now+9000));
    uint64_t t=now_ms();CHECK(!room_broker_gate_start(&start_gate,t,t+4000));
    leave();xTaskNotifyGive(broker_owner);
    CHECK(xSemaphoreTake(stopped,pdMS_TO_TICKS(4000))==pdTRUE);
    enter();CHECK(start_gate.life.phase==ROOM_BROKER_IDLE&&!admitted()&&!live(1)&&!live(2));leave();
    puts("MQTT_PROTECTED_START_CANCELLED_BEFORE_ENTRY_OK");
}
static void check_peer_closed(int fd){
    uint8_t byte;ssize_t n=recv(fd,&byte,1,0);
    CHECK(n==0||(n<0&&(errno==ECONNRESET||errno==ENOTCONN)));
}
static void timeout_ms(int fd,unsigned ms){
    struct timeval tv={.tv_sec=ms/1000u,.tv_usec=(ms%1000u)*1000u};
    CHECK(setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof tv)==0);
    CHECK(setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof tv)==0);
}
static int local_socket(void){
    int64_t deadline=esp_timer_get_time()+4000000;
    struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=htons(PORT)};
    CHECK(inet_pton(AF_INET,"127.0.0.1",&addr.sin_addr)==1);
    for(;;){
        int fd=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);CHECK(fd>=0);
        timeout_ms(fd,2000);
        if(connect(fd,(struct sockaddr *)&addr,sizeof addr)==0)return fd;
        CHECK(close(fd)==0);
        CHECK(esp_timer_get_time()<deadline);
        vTaskDelay(pdMS_TO_TICKS(25)+1);
    }
}
static void write_all(int fd,const uint8_t *p,size_t n){
    while(n){ssize_t k=send(fd,p,n,0);CHECK(k>0&&(size_t)k<=n);p+=k;n-=(size_t)k;}
}
static void read_all(int fd,uint8_t *p,size_t n){
    while(n){ssize_t k=recv(fd,p,n,0);CHECK(k>0&&(size_t)k<=n);p+=k;n-=(size_t)k;}
}
static size_t add_string(uint8_t *buf,size_t used,const char *s){
    size_t n=strlen(s);CHECK(used<=BODY_CAP&&n<=BODY_CAP-used&&BODY_CAP-used-n>=2);
    buf[used++]=(uint8_t)(n>>8);buf[used++]=(uint8_t)n;
    memcpy(buf+used,s,n);return used+n;
}
static void packet(int fd,uint8_t type,const uint8_t *body,size_t len){
    CHECK(len<=BODY_CAP);uint8_t head[]={type,(uint8_t)len};
    write_all(fd,head,sizeof head);if(len)write_all(fd,body,len);
}
static size_t packet_body(int fd,uint8_t expected,uint8_t *body){
    uint8_t head[2];read_all(fd,head,sizeof head);
    CHECK(head[0]==expected&&head[1]<=BODY_CAP);
    if(head[1])read_all(fd,body,head[1]);
    return head[1];
}
static void connect_packet(int fd,const char *id,const char *user,const char *pw){
    uint8_t body[BODY_CAP]={0,4,'M','Q','T','T',4,2,0,15};
    size_t len=10;len=add_string(body,len,id);
    if(user&&pw){body[7]|=0xc0;len=add_string(body,len,user);len=add_string(body,len,pw);}
    else CHECK(!user&&!pw);
    packet(fd,0x10,body,len);
}
static int connect_ok(const char *id){
    int fd=local_socket();uint8_t body[BODY_CAP];
    connect_packet(fd,id,id,fixture_password);
    CHECK(packet_body(fd,0x20,body)==2&&body[0]==0&&body[1]==0);
    return fd;
}
static void subscribe(int fd,const char *name,uint8_t result){
    uint8_t body[BODY_CAP]={0,1};size_t len=add_string(body,2,name);
    CHECK(len<BODY_CAP);body[len++]=0;packet(fd,0x82,body,len);
    CHECK(packet_body(fd,0x90,body)==3&&body[0]==0&&body[1]==1&&body[2]==result);
}
static void publish_bytes(int fd,const char *topic,const uint8_t *value,size_t n){
    uint8_t body[BODY_CAP];size_t len=add_string(body,0,topic);
    CHECK(n<=BODY_CAP-len);memcpy(body+len,value,n);packet(fd,0x30,body,len+n);
}
static void receive_bytes(int fd,const char *topic,uint8_t *out,size_t n){
    uint8_t body[BODY_CAP];size_t len=packet_body(fd,0x30,body),tn=strlen(topic);
    CHECK(len==2+tn+n&&body[0]==0&&body[1]==tn&&!memcmp(body+2,topic,tn));
    memcpy(out,body+2+tn,n);
}
static bool wr(void *p,uint8_t c){(void)p;return c==0x94||c==0xfd;}
static bool rd(void *p,uint8_t *f,size_t n){
    (void)p;CHECK(n==6);f[0]=0x60;f[1]=0;f[2]=sht40_crc(f[0],f[1]);
    f[3]=0x80;f[4]=0;f[5]=sht40_crc(f[3],f[4]);return true;
}
static void wait_ms(void *p,uint32_t ms){(void)p;vTaskDelay(pdMS_TO_TICKS(ms)+1);}
static uint64_t sample_now(void *p){(void)p;return now_ms();}
static void measurement_task(void *arg){
    (void)arg;room_mqtt_owner owner;room_owner_init(&owner);
    room_sensor_service service={0};
    CHECK(room_owner_configure(&owner,1000,0,now_ms()));
    const room_bus bus={NULL,wr,rd,wait_ms,sample_now};
    while(!atomic_load(&measurement_stop)){
        room_sensor_service_begin(&service,&owner,&channel,now_ms());
        room_owner_poll(&owner,&bus);
        room_sensor_service_finish(&service,&owner,&channel,now_ms());
        CHECK(!owner.fault);
        vTaskDelay(pdMS_TO_TICKS(20)+1);
    }
    room_handoff_idf_stop(&channel);
    CHECK(xSemaphoreGive(measurement_stopped)==pdTRUE);vTaskDelete(NULL);
}
static void ping_only(int fd){
    uint8_t body[BODY_CAP];packet(fd,0xc0,NULL,0);CHECK(packet_body(fd,0xd0,body)==0);
}
/* Only the disposable fixture provisions its separate records. */
static bool disk_read(void *ctx,uint8_t *p,size_t *n){
    nvs_handle_t h;
    if(nvs_open("peer_fixture",NVS_READONLY,&h)!=ESP_OK)return false;
    esp_err_t e=nvs_get_blob(h,(const char *)ctx,p,n);nvs_close(h);return e==ESP_OK;
}
static bool disk_commit(void *ctx,const uint8_t *p,size_t n){
    nvs_handle_t h;
    if(nvs_open("peer_fixture",NVS_READWRITE,&h)!=ESP_OK)return false;
    esp_err_t e=nvs_set_blob(h,(const char *)ctx,p,n);
    if(e==ESP_OK)e=nvs_commit(h);
    nvs_close(h);return e==ESP_OK;
}
static uint64_t reserve(room_boot_store *store,bool provision,uint64_t seed){
    uint8_t bytes[ROOM_BOOT_RECORD_SIZE];uint64_t epoch=0;
    if(provision){
        CHECK(!room_boot_reserve(store,&epoch)&&!epoch);
        room_boot_record(seed,bytes);CHECK(store->commit(store->ctx,bytes,sizeof bytes));
    }
    CHECK(room_boot_reserve(store,&epoch));return epoch;
}
static bool same_link(room_lease_link a,room_lease_link b){
    return a.receiver_boot==b.receiver_boot&&a.sensor_boot==b.sensor_boot&&a.association==b.association;
}
void app_main(void){
    CHECK(nvs_flash_init()==ESP_OK);CHECK(esp_netif_init()==ESP_OK);
    CHECK(esp_event_loop_create_default()==ESP_OK);
    char reader_key[]="reader",sensor_key[]="sensor";
    room_boot_store reader_store={reader_key,disk_read,disk_commit},sensor_store={sensor_key,disk_read,disk_commit};
    uint64_t rb=reserve(&reader_store,true,0),sb=reserve(&sensor_store,true,16),rg=0,sg=0;
    CHECK(rb==1&&sb==17);
    room_peer_receiver pr;room_peer_sensor ps;
    CHECK(room_peer_receiver_init(&pr,rb,4000,now_ms())&&room_peer_sensor_init(&ps,sb));
    stopped=xSemaphoreCreateBinary();lock=xSemaphoreCreateMutex();measurement_stopped=xSemaphoreCreateBinary();CHECK(stopped&&lock&&measurement_stopped);
    CHECK(room_handoff_idf_init(&channel,4000));
    CHECK(xTaskCreate(measurement_task,"sensor_owner",4096,NULL,3,NULL)==pdPASS);
    CHECK(xTaskCreate(broker_task,"peer_broker",12288,NULL,3,&broker_owner)==pdPASS);
    initialize_evidence();
    start_broker(1);
    uint8_t previous_req[ROOM_EXCHANGE_REQUEST_SIZE]={0},previous_rep[ROOM_EXCHANGE_REPLY_SIZE]={0};
    room_lease_link previous_link={0};
    uint64_t old_rb=0,old_sb=0,old_rg=0,old_sg=0;
    uint64_t old_sid=0,old_rid=0;
    for(unsigned phase=0;phase<6;phase++){
        if(phase==3)start_broker(2);
        if(phase==1){sb=reserve(&sensor_store,false,0);sg=0;CHECK(sb==18&&rb==1);CHECK(room_peer_sensor_init(&ps,sb));}
        if(phase==2){rb=reserve(&reader_store,false,0);rg=0;CHECK(rb==2&&sb==18);CHECK(room_peer_receiver_init(&pr,rb,4000,now_ms()));}
        int reader=connect_ok("fixture-reader"),sensor=connect_ok("fixture-sensor");
        subscribe(reader,reply_topic,0);subscribe(sensor,request_topic,0);
        enter();uint64_t sid=live(2),rid=live(1);
        CHECK(sid&&rid&&sid!=rid&&sid>old_sid&&rid>old_rid);
        if(phase){
            CHECK(!room_sessions_bind(&sessions,worker_generation,1,old_rid));
            CHECK(!room_sessions_bind(&sessions,worker_generation,2,old_sid));
            CHECK(!room_sessions_close(&sessions,worker_generation,1,old_rid));
            CHECK(!room_sessions_close(&sessions,worker_generation,2,old_sid));
            CHECK(live(1)==rid&&live(2)==sid);
            printf("MQTT_SESSION_OLD_BIND_DENIED phase=%u\n",phase);
        }
        leave();
        room_lease_link rl,sl;
        /* Native authenticated connection IDs become the trusted logical
         * generation; boot identities remain synthetic reserved fixture values. */
        rg=rid;sg=sid;
        CHECK(room_peer_receiver_connect(&pr,rb,rg,sb,now_ms(),&rl));
        CHECK(room_peer_sensor_connect(&ps,sb,sg,rb,rl));
        printf("MQTT_SESSION_NATIVE_BIND_OK phase=%u\n",phase);
        if(phase){
            CHECK(!same_link(rl,previous_link));
            room_peer_receiver_disconnect(&pr,old_rb,old_rg,now_ms());
            room_peer_sensor_disconnect(&ps,old_sb,old_sg);
        }
        CHECK(room_peer_receiver_link(&pr,rb,rg,&rl)&&room_peer_sensor_link(&ps,sb,sg,&sl)&&same_link(rl,sl));
        /* Explicit ownership handoff: exchange is sole lease owner until
         * it returns the updated lease to pr at the end of this round. */
        room_exchange_receiver rx={.lease=pr.lease};
        CHECK(room_handoff_idf_open_bound(&channel,sid,(room_handoff_link){sl.receiver_boot,sl.sensor_boot,sl.association}));
        uint8_t request[ROOM_EXCHANGE_REQUEST_SIZE],received_req[ROOM_EXCHANGE_REQUEST_SIZE];
        uint8_t response[ROOM_EXCHANGE_REPLY_SIZE],received_rep[ROOM_EXCHANGE_REPLY_SIZE];
        CHECK(room_exchange_issue(&rx,now_ms(),4000,request));
        if(phase){
            int32_t absent;
            CHECK(!room_exchange_receive(&rx,now_ms(),rl,previous_rep,sizeof previous_rep));
            CHECK(!room_exchange_temperature(&rx,now_ms(),rl,&absent)&&!absent);
        }
        stage(1,request,sizeof request,rx.lease.deadline);
        publish_bytes(reader,request_topic,request,sizeof request);
        receive_bytes(sensor,request_topic,received_req,sizeof received_req);
        CHECK(!memcmp(request,received_req,sizeof request));
        room_handoff_id id;uint64_t deadline=0;
        /* Previous boot/link envelopes are rejected by the exchange parser.
         * The real measurement task handles only the admitted current request. */
        if(phase){
            room_mqtt_owner scratch;room_owner_init(&scratch);room_lease_request q;
            CHECK(room_owner_bind(&scratch,sid,now_ms()));
            CHECK(!room_exchange_begin(&scratch,sl,sid,now_ms(),3000,previous_req,sizeof previous_req,&q));
            printf("MQTT_PEER_OLD_EXCHANGE_DENIED phase=%u\n",phase);
        }
        CHECK(room_handoff_idf_submit(&channel,sid,rx.lease.deadline,received_req,sizeof received_req,&id));
        while(!room_handoff_idf_take(&channel,id,&deadline,response)){
            CHECK(now_ms()<rx.lease.deadline);vTaskDelay(1);
        }
        if(deadline>rx.lease.deadline)deadline=rx.lease.deadline;
        unsigned capture_ok=atomic_load(&reply_capture_ok),capture_denied=atomic_load(&reply_capture_denied);
        unsigned current_ok=atomic_load(&reply_current_ok),current_denied=atomic_load(&reply_current_denied);
        stage_reply(id,response,sizeof response,deadline,phase==5);
        if(phase==4)room_handoff_idf_invalidate(&channel);
        publish_bytes(sensor,reply_topic,response,sizeof response);
        int32_t milli;
        if(phase<4){
            receive_bytes(reader,reply_topic,received_rep,sizeof received_rep);
            CHECK(!memcmp(response,received_rep,sizeof response));
            CHECK(room_exchange_receive(&rx,now_ms(),rl,received_rep,sizeof received_rep));
            CHECK(room_exchange_temperature(&rx,now_ms(),rl,&milli)&&milli==20626);
            CHECK(!room_exchange_receive(&rx,now_ms(),rl,received_rep,sizeof received_rep));
            CHECK(atomic_load(&reply_capture_ok)==capture_ok+1&&atomic_load(&reply_current_ok)==current_ok+1);
            printf("MQTT_SENSOR_GATE_ROUNDTRIP_OK phase=%u\n",phase);
        }else{
            uint64_t until=now_ms()+2000;
            while(atomic_load(&reply_current_denied)==current_denied){CHECK(now_ms()<until);vTaskDelay(1);}
            CHECK(atomic_load(&reply_current_denied)==current_denied+1&&atomic_load(&reply_current_ok)==current_ok);
            if(phase==4)CHECK(atomic_load(&reply_capture_denied)==capture_denied+1&&atomic_load(&reply_capture_ok)==capture_ok);
            else CHECK(atomic_load(&reply_capture_ok)==capture_ok+1&&atomic_load(&reply_capture_denied)==capture_denied);
            ping_only(reader);
            CHECK(!room_exchange_temperature(&rx,now_ms(),rl,&milli)&&!milli);
            memcpy(received_rep,response,sizeof received_rep);
            printf("MQTT_SENSOR_GATE_REVOKED_OK phase=%u\n",phase);
        }
        memcpy(previous_req,request,sizeof request);memcpy(previous_rep,received_rep,sizeof received_rep);
        previous_link=rl;old_rb=rb;old_sb=sb;old_rg=rg;old_sg=sg;old_sid=sid;old_rid=rid;
        if(phase<4)printf("MQTT_PEER_ROUNDTRIP_OK phase=%u reader=%llu sensor=%llu\n",phase,(unsigned long long)rb,(unsigned long long)sb);
        if(phase==0){
            CHECK(now_ms()<deadline&&room_handoff_idf_current(&channel,id,response,sizeof response));
            CHECK(close(reader)==0);reader=-1;
            wait_native_close(1,rid);
            CHECK(now_ms()<deadline&&!room_handoff_idf_current(&channel,id,response,sizeof response));
            puts("MQTT_NATIVE_CLOSE_FRESH_GRANT_REVOKED_OK");
        }
        while(now_ms()<rx.lease.deadline)vTaskDelay(1);
        CHECK(!room_exchange_temperature(&rx,now_ms(),rl,&milli)&&!milli);
        printf("MQTT_PEER_EXPIRED_OK phase=%u\n",phase);
        pr.lease=rx.lease;
        room_peer_receiver_disconnect(&pr,rb,rg,now_ms());room_peer_sensor_disconnect(&ps,sb,sg);
        CHECK(!room_peer_receiver_link(&pr,rb,rg,&rl)&&!room_peer_sensor_link(&ps,sb,sg,&sl));
        room_handoff_idf_close(&channel,sid);
        if(phase==2||phase==5){
            stop_broker(phase==2?1:2);
            check_peer_closed(reader);check_peer_closed(sensor);
            printf("MQTT_BROKER_LIFECYCLE_SOCKETS_CLOSED phase=%u\n",phase);
        }else{
            /* No manual slot retirement. Exercise both transport close and
             * normal MQTT DISCONNECT; native owner must clear each binding. */
            if(reader>=0){
                if(phase==1)packet(reader,0xe0,NULL,0);
                CHECK(close(reader)==0);reader=-1;
                wait_native_close(1,rid);
            }
            if(phase==3)packet(sensor,0xe0,NULL,0);
            CHECK(close(sensor)==0);sensor=-1;
            wait_native_close(2,sid);
            enter();
            CHECK(!live(1)&&!live(2));
            CHECK(!room_sessions_bind(&sessions,worker_generation,1,rid));
            CHECK(!room_sessions_bind(&sessions,worker_generation,2,sid));
            leave();
            printf("MQTT_NATIVE_CLOSE_PAIR_OK phase=%u\n",phase);
            printf("MQTT_SESSION_RETIRED_OK phase=%u\n",phase);
        }
        if(reader>=0)CHECK(close(reader)==0);
        if(sensor>=0)CHECK(close(sensor)==0);
    }
    cancel_before_entry();
    atomic_store(&measurement_stop,true);CHECK(xSemaphoreTake(measurement_stopped,pdMS_TO_TICKS(4000))==pdTRUE);
    puts("MQTT_SENSOR_GATE_QEMU_PASS");puts("MQTT_BROKER_LIFECYCLE_QEMU_PASS");puts("MQTT_PROTECTED_START_QEMU_PASS");puts("MQTT_SESSION_BINDING_QEMU_PASS");puts("MQTT_NATIVE_CLOSE_QEMU_PASS");fflush(stdout);
}
