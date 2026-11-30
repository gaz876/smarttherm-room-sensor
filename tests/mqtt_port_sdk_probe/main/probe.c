/* Isolated QEMU-only loopback fixture, never linked into sensor firmware.
 * Synthetic identities and samples only. No physical network or controller.
 * Local synchronized stop intent, observed by owner only; no network stop command. */
#include "mosq_broker.h"
#include "mosquitto_plugin.h"
#include "room_mqtt_policy.h"
#include "room_mqtt_store_binding.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "lwip/sockets.h"
#include "lwip/inet.h"
#include <errno.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#define CHECK(x) do { if(!(x)){printf("MQTT_RUNTIME_FAIL line=%d errno=%d\n",__LINE__,errno);fflush(stdout);abort();} } while(0)
enum { PORT=18883, BODY_CAP=127 };
static const char topic[]="fixture/room/value";
static const char other[]="fixture/room/other";
static const char fixture_password[]="synthetic-fixture-only";
static atomic_uint auth_ok,auth_no,acl_no,acl_read,acl_write,acl_sub,stop_hits;
static atomic_bool stop_requested, expect_start_failure;
static atomic_uint owner_polls;
static atomic_uint fixture_now_ms, stale_write, stale_read, expiry_routed;
static atomic_uint sensor_session, reader_session;
static atomic_bool hold_outbound, hold_seen;
static atomic_uint origin_drops;
static TaskHandle_t broker_owner;
static SemaphoreHandle_t start_gate,stopped_gate;
/* Linker wrappers belong exclusively to this synthetic fixture. One selected
 * allocation fails in a named startup stage; other calls use real allocator.
 * The owner alone accesses active_stage and allocation_index. */
enum { FAULT_NONE, FAULT_KEEPALIVE, FAULT_DB, FAULT_RETAIN, FAULT_MUX, FAULT_LISTENER, FAULT_END };
static atomic_uint fault_selected, fault_hits;
static unsigned active_stage, allocation_index;
static bool fail_allocation(void){
    if(xTaskGetCurrentTaskHandle()!=broker_owner || !active_stage ||
       active_stage!=atomic_load(&fault_selected))return false;
    unsigned target=(active_stage==FAULT_DB||active_stage==FAULT_RETAIN)?2u:1u;
    if(++allocation_index!=target)return false;
    atomic_fetch_add(&fault_hits,1u);
    return true;
}
void *__real_mosquitto__calloc(size_t,size_t);
void *__wrap_mosquitto__calloc(size_t n,size_t size){
    if(fail_allocation())return NULL;
    return __real_mosquitto__calloc(n,size);
}
void *__real_mosquitto__realloc(void *,size_t);
void *__wrap_mosquitto__realloc(void *p,size_t size){
    if(fail_allocation())return NULL;
    return __real_mosquitto__realloc(p,size);
}
struct mosquitto__config;
struct mosquitto__listener_sock;
int __real_keepalive__init(void);
int __real_db__open(struct mosquitto__config *);
int __real_retain__init(void);
int __real_mux__init(struct mosquitto__listener_sock *,int);
#define STAGE_CALL(stage,expr) do { unsigned saved=active_stage, idx=allocation_index; \
    active_stage=(stage); allocation_index=0; int result=(expr); \
    active_stage=saved; allocation_index=idx; return result; } while(0)
int __wrap_keepalive__init(void){STAGE_CALL(FAULT_KEEPALIVE,__real_keepalive__init());}
int __wrap_db__open(struct mosquitto__config *c){STAGE_CALL(FAULT_DB,__real_db__open(c));}
int __wrap_retain__init(void){STAGE_CALL(FAULT_RETAIN,__real_retain__init());}
int __wrap_mux__init(struct mosquitto__listener_sock *s,int n){STAGE_CALL(FAULT_MUX,__real_mux__init(s,n));}
/* Explicit hook in the isolated fixture copy, independent of linker wrapping. */
bool room_fixture_fail_listener_alloc(void){
    if(xTaskGetCurrentTaskHandle()!=broker_owner ||
       atomic_load(&fault_selected)!=FAULT_LISTENER)return false;
    atomic_fetch_add(&fault_hits,1u);
    puts("MQTT_FIXTURE_LISTENER_ALLOC_INJECTED");
    return true;
}
#undef STAGE_CALL

static room_mqtt_role role_for(const char *user,const char *id){
    if(!user||!id||strcmp(user,id))return ROOM_MQTT_ROLE_NONE;
    if(!strcmp(user,"fixture-sensor"))return ROOM_MQTT_ROLE_SENSOR;
    if(!strcmp(user,"fixture-reader"))return ROOM_MQTT_ROLE_RECEIVER;
    return ROOM_MQTT_ROLE_NONE;
}
static int authenticate(const char *id,const char *user,const char *pw,int len){
    bool ok=role_for(user,id)!=ROOM_MQTT_ROLE_NONE&&pw&&
        len==(int)(sizeof fixture_password-1)&&!memcmp(pw,fixture_password,sizeof fixture_password-1);
    if(ok)atomic_fetch_add(&auth_ok,1u);else atomic_fetch_add(&auth_no,1u);
    return ok?0:MOSQ_ERR_AUTH;
}
/* Immutable test-only sample identities/deadlines. In a real adapter, the
 * deadline must come from trusted measurement/session metadata, not value
 * equality. The virtual clock permits exact expiry boundary tests. */
static unsigned fixture_deadline(const void *payload,uint32_t len,bool *expire_on_route){
    static const struct {const char *value;unsigned deadline;bool advance;} samples[]={
        {"20.0",10000,false},{"21.5",200,false},{"22.5",400,false},
        {"18.1",100,false},{"18.2",300,false},{"19.1",150,true},{"19.2",350,true}
    };
    *expire_on_route=false;
    if(!payload)return 0;
    for(unsigned i=0;i<sizeof samples/sizeof samples[0];i++){
        if(strlen(samples[i].value)==len&&!memcmp(payload,samples[i].value,len)){
            *expire_on_route=samples[i].advance;
            return samples[i].deadline;
        }
    }
    return 0;
}
/* Actual measurement path: the synthetic SHT40 bus exercises the existing
 * acquisition code. The trusted staged result is owned by the broker task.
 * The supervisor reads it only after the release/acquire completion flag. */
static atomic_bool actual_mode;
static atomic_uint stage_request,stage_done,stamp_drops;
static room_mqtt_owner measurement_owner;
static room_owner_result staged;
static uint64_t bound_association,legacy_serial;
typedef struct {uint64_t now;} actual_bus_state;
static bool actual_wr(void *p,uint8_t cmd){(void)p;return cmd==0x94||cmd==0xfd;}
static bool actual_rd(void *p,uint8_t *f,size_t n){
    (void)p;CHECK(n==6);f[0]=0x60;f[1]=0;f[2]=sht40_crc(f[0],f[1]);
    f[3]=0x80;f[4]=0;f[5]=sht40_crc(f[3],f[4]);return true;
}
static void actual_wait(void *p,uint32_t ms){((actual_bus_state*)p)->now+=ms;}
static uint64_t actual_now(void *p){return ((actual_bus_state*)p)->now;}
static void stage_pump(void){
    unsigned request=atomic_load(&stage_request);
    if(request==atomic_load(&stage_done))return;
    CHECK(atomic_load(&actual_mode));
    uint64_t association=atomic_load(&sensor_session);
    actual_bus_state s={(uint64_t)atomic_load(&fixture_now_ms)+1000};
    if(bound_association!=association){
        room_owner_init(&measurement_owner);
        CHECK(room_owner_bind(&measurement_owner,association,s.now));
        bound_association=association;
    }
    CHECK(room_owner_configure(&measurement_owner,1000,0,s.now));
    CHECK(room_owner_request(&measurement_owner,association,request,s.now,500));
    room_bus b={&s,actual_wr,actual_rd,actual_wait,actual_now};
    room_owner_poll(&measurement_owner,&b);
    CHECK(room_owner_take(&measurement_owner,association,request,s.now,&staged));
    CHECK(s.now<UINT32_MAX&&staged.deadline<UINT32_MAX);
    atomic_store(&fixture_now_ms,(unsigned)s.now);
    atomic_store(&stage_done,request);
}
bool room_mosq_capture_sample(uint64_t session,const void *payload,uint32_t len,uint64_t stamp[6]){
    CHECK(xTaskGetCurrentTaskHandle()==broker_owner);
    unsigned now=atomic_load(&fixture_now_ms);
    if(atomic_load(&actual_mode)){
        room_store_stamp s;
        if(!room_store_capture(&measurement_owner,&staged,session,payload,len,now,&s))return false;
        stamp[0]=2;stamp[1]=s.association;stamp[2]=s.ticket;
        stamp[3]=s.settings;stamp[4]=s.acquisition;stamp[5]=s.deadline;
        return true;
    }
    bool advance=false;unsigned deadline=fixture_deadline(payload,len,&advance);
    if(!session||now>=deadline||legacy_serial==UINT64_MAX)return false;
    stamp[0]=1;stamp[1]=session;stamp[2]=++legacy_serial;
    stamp[3]=1;stamp[4]=1;stamp[5]=deadline;return true;
}
bool room_mosq_sample_current(uint64_t session,const void *payload,uint32_t len,const uint64_t stamp[6]){
    CHECK(xTaskGetCurrentTaskHandle()==broker_owner);
    unsigned now=atomic_load(&fixture_now_ms);
    bool ok;
    if(atomic_load(&actual_mode)){
        room_store_stamp s={stamp[1],stamp[2],stamp[3],stamp[4],stamp[5]};
        ok=stamp[0]==2&&room_store_current(&measurement_owner,&staged,&s,session,payload,len,now);
        if(!ok)atomic_fetch_add(&stamp_drops,1u);
    }else ok=stamp[0]==1&&stamp[1]==session&&stamp[2]&&stamp[3]&&stamp[4]&&now<stamp[5];
    return ok;
}
static int authorize(uint64_t session,const char *user,const char *id,const char *requested,
                     const void *payload,uint32_t len,uint8_t qos,bool retain,int access){
    room_mqtt_op op;
    switch(access){
        case MOSQ_ACL_READ: op=ROOM_MQTT_DELIVER;break;
        case MOSQ_ACL_WRITE: op=ROOM_MQTT_SEND;break;
        case MOSQ_ACL_SUBSCRIBE: op=ROOM_MQTT_SUBSCRIBE;break;
        default: atomic_fetch_add(&acl_no,1u);return MOSQ_ERR_ACL_DENIED;
    }
    CHECK(xTaskGetCurrentTaskHandle()==broker_owner);
    CHECK(session>0 && session<=UINT32_MAX);
    room_mqtt_role role=role_for(user,id);
    if(role==ROOM_MQTT_ROLE_SENSOR)atomic_store(&sensor_session,(unsigned)session);
    if(role==ROOM_MQTT_ROLE_RECEIVER)atomic_store(&reader_session,(unsigned)session);
    bool advance=false;
    unsigned now=atomic_load(&fixture_now_ms);
    uint64_t deadline=atomic_load(&actual_mode)?UINT64_MAX:fixture_deadline(payload,len,&advance);
    bool ok=requested&&(!len||payload)&&room_mqtt_policy_allow(role,op,
        (room_mqtt_span){topic,sizeof topic-1},(room_mqtt_span){requested,strlen(requested)},
        qos,retain,len,now,deadline);
    if(!ok){
        if(deadline&&now>=deadline){
            if(op==ROOM_MQTT_SEND)atomic_fetch_add(&stale_write,1u);
            if(op==ROOM_MQTT_DELIVER)atomic_fetch_add(&stale_read,1u);
        }
        atomic_fetch_add(&acl_no,1u);return MOSQ_ERR_ACL_DENIED;
    }
    /* Route one sample while fresh, then expire it before the outbound
     * policy recheck. No delay, no scheduling assumption, no clock reset. */
    if(op==ROOM_MQTT_DELIVER&&advance){
        atomic_fetch_add(&expiry_routed,1u);
        atomic_store(&fixture_now_ms,deadline);
    }
    if(op==ROOM_MQTT_DELIVER)atomic_fetch_add(&acl_read,1u);
    if(op==ROOM_MQTT_SEND)atomic_fetch_add(&acl_write,1u);
    if(op==ROOM_MQTT_SUBSCRIBE)atomic_fetch_add(&acl_sub,1u);
    return 0;
}
/* Test-only hooks, called solely on the broker owner. */
bool room_fixture_hold_outbound(void){
    CHECK(xTaskGetCurrentTaskHandle()==broker_owner);
    bool hold=atomic_load(&hold_outbound);
    if(hold)atomic_store(&hold_seen,true);
    return hold;
}
void room_fixture_origin_drop(void){
    CHECK(xTaskGetCurrentTaskHandle()==broker_owner);
    atomic_fetch_add(&origin_drops,1u);
}
static bool owner_stop_requested(void){
    CHECK(xTaskGetCurrentTaskHandle()==broker_owner);
    atomic_fetch_add(&owner_polls,1u);
    stage_pump();
    bool requested=atomic_load(&stop_requested);
    if(requested)atomic_fetch_add(&stop_hits,1u);
    return requested;
}
static struct mosq_broker_config cfg={
    .host="127.0.0.1",.port=PORT,.handle_connect_cb=authenticate,.room_acl_cb=authorize,
    .room_stop_requested_cb=owner_stop_requested
};
static void broker_task(void *unused){
    (void)unused;
    for(;;){
        CHECK(xSemaphoreTake(start_gate,portMAX_DELAY)==pdTRUE);
        unsigned fault=atomic_load(&fault_selected);
        int rc=mosq_broker_run(&cfg);
        int expected=fault==FAULT_LISTENER?MOSQ_ERR_UNKNOWN:
            fault?MOSQ_ERR_NOMEM:atomic_load(&expect_start_failure)?MOSQ_ERR_UNKNOWN:MOSQ_ERR_SUCCESS;
        CHECK(rc==expected);
        CHECK(fault||atomic_load(&expect_start_failure)||atomic_load(&stop_requested));
        CHECK(xSemaphoreGive(stopped_gate)==pdTRUE);
    }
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
static void connect_denied(const char *id,const char *user,const char *pw){
    int fd=local_socket();connect_packet(fd,id,user,pw);
    uint8_t first=0;ssize_t n=recv(fd,&first,1,0);
    if(n==1){
        uint8_t tail[3];CHECK(first==0x20);read_all(fd,tail,sizeof tail);
        CHECK(tail[0]==2&&tail[1]==0&&tail[2]!=0);
    }else CHECK(n==0||(n<0&&(errno==ECONNRESET||errno==ECONNABORTED)));
    CHECK(close(fd)==0);
}
static void subscribe(int fd,const char *name,uint8_t result){
    uint8_t body[BODY_CAP]={0,1};size_t len=add_string(body,2,name);
    CHECK(len<BODY_CAP);body[len++]=0;packet(fd,0x82,body,len);
    CHECK(packet_body(fd,0x90,body)==3&&body[0]==0&&body[1]==1&&body[2]==result);
}
static void publish(int fd,const char *name,const char *value){
    uint8_t body[BODY_CAP];size_t len=add_string(body,0,name),n=strlen(value);
    CHECK(n<=BODY_CAP-len);memcpy(body+len,value,n);packet(fd,0x30,body,len+n);
}
static void ping(int fd){
    uint8_t body[BODY_CAP];packet(fd,0xc0,NULL,0);
    CHECK(packet_body(fd,0xd0,body)==0);
}
static void receive_value(int fd,const char *value){
    uint8_t body[BODY_CAP];size_t len=packet_body(fd,0x30,body),n=strlen(value);
    CHECK(len==2+sizeof topic-1+n&&body[0]==0&&body[1]==sizeof topic-1&&
        !memcmp(body+2,topic,sizeof topic-1)&&!memcmp(body+2+sizeof topic-1,value,n));
}
static void quiet(int fd){
    uint8_t byte;timeout_ms(fd,300);
    ssize_t n=recv(fd,&byte,1,0);
    CHECK(n<0&&(errno==EAGAIN||errno==EWOULDBLOCK));
    timeout_ms(fd,2000);
}
static void expect_closed_client(int fd){
    uint8_t byte;ssize_t n=recv(fd,&byte,1,0);
    CHECK(n==0||(n<0&&(errno==ECONNRESET||errno==ECONNABORTED)));
    CHECK(close(fd)==0);
}
static void expect_listener_closed(void){
    struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=htons(PORT)};
    CHECK(inet_pton(AF_INET,"127.0.0.1",&addr.sin_addr)==1);
    int fd=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);CHECK(fd>=0);
    timeout_ms(fd,2000);
    /* Pinned lwIP maps a TCP reset, including SYN-SENT reset, to ECONNRESET.
     * Require a failed connect with an explicit refusal/reset, never timeout. */
    int rc=connect(fd,(struct sockaddr *)&addr,sizeof addr);
    int connect_errno=errno;
    CHECK(rc<0 && (connect_errno==ECONNREFUSED || connect_errno==ECONNRESET));
    printf("MQTT_LIFECYCLE_LISTENER_CLOSED errno=%d\n",connect_errno);
    CHECK(close(fd)==0);
}
/* Local bind conflict exercises real partial startup on the same owner task.
 * Keep the independently owned socket open across both rejected starts. */
static void qualify_allocation_failures(unsigned cycle){
    for(unsigned stage=FAULT_KEEPALIVE;stage<FAULT_END;stage++){
        unsigned before=atomic_load(&fault_hits);
        atomic_store(&fault_selected,stage);
        CHECK(xSemaphoreGive(start_gate)==pdTRUE);
        CHECK(xSemaphoreTake(stopped_gate,pdMS_TO_TICKS(4000))==pdTRUE);
        CHECK(atomic_load(&fault_hits)==before+1);
        atomic_store(&fault_selected,FAULT_NONE);
        CHECK(heap_caps_check_integrity_all(true));
        expect_listener_closed();
        printf("MQTT_STARTUP_ALLOC_FAIL_OK cycle=%u stage=%u\n",cycle,stage);
    }
}
static void qualify_failed_start(unsigned cycle){
    int holder=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);CHECK(holder>=0);
    struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=htons(PORT)};
    CHECK(inet_pton(AF_INET,"127.0.0.1",&addr.sin_addr)==1);
    CHECK(bind(holder,(struct sockaddr *)&addr,sizeof addr)==0);
    CHECK(listen(holder,1)==0);
    atomic_store(&expect_start_failure,true);
    for(unsigned attempt=1;attempt<=2;attempt++){
        CHECK(xSemaphoreGive(start_gate)==pdTRUE);
        CHECK(xSemaphoreTake(stopped_gate,pdMS_TO_TICKS(10000))==pdTRUE);
        struct sockaddr_in actual={0};socklen_t len=sizeof actual;
        CHECK(getsockname(holder,(struct sockaddr *)&actual,&len)==0);
        CHECK(actual.sin_port==htons(PORT)&&actual.sin_addr.s_addr==addr.sin_addr.s_addr);
        printf("MQTT_PARTIAL_START_OK cycle=%u attempt=%u\n",cycle,attempt);
    }
    atomic_store(&expect_start_failure,false);
    CHECK(close(holder)==0);
    expect_listener_closed();
}
/* No client connection is needed. One stop after the owner enters its
 * loop, another prearmed before startup; both must return and restart. */
static void qualify_idle_stop(unsigned cycle){
    unsigned before=atomic_load(&owner_polls), hits=atomic_load(&stop_hits);
    CHECK(!atomic_load(&stop_requested));
    if(cycle==2)atomic_store(&stop_requested,true);
    CHECK(xSemaphoreGive(start_gate)==pdTRUE);
    int64_t deadline=esp_timer_get_time()+4000000;
    if(cycle==1){
        while(atomic_load(&owner_polls)==before){
            CHECK(esp_timer_get_time()<deadline);
            vTaskDelay(1);
        }
        atomic_store(&stop_requested,true);
    }
    atomic_store(&stop_requested,true);
    CHECK(xSemaphoreTake(stopped_gate,pdMS_TO_TICKS(4000))==pdTRUE);
    CHECK(atomic_load(&stop_hits)==hits+1);
    CHECK(atomic_load(&owner_polls)>before);
    atomic_store(&stop_requested,false);
    expect_listener_closed();
    printf("MQTT_OWNER_IDLE_STOP_OK cycle=%u\n",cycle);
}
/* Let lwIP finish normal TCP teardown before comparing allocated heap. */
static size_t settled_heap(unsigned batch){
    const uint32_t wait_ms=2u*CONFIG_LWIP_TCP_MSL+5000u;
    vTaskDelay(pdMS_TO_TICKS(wait_ms)+1);
    CHECK(heap_caps_check_integrity_all(true));
    size_t free=heap_caps_get_free_size(MALLOC_CAP_8BIT);
    printf("MQTT_RUNTIME_SETTLED batch=%u free=%u wait_ms=%u\n",batch,(unsigned)free,(unsigned)wait_ms);
    fflush(stdout);
    return free;
}
/* Supervisor requests a new acquisition; never mutates owner state. */
static void next_stage(void){
    unsigned wanted=atomic_fetch_add(&stage_request,1u)+1u;
    int64_t deadline=esp_timer_get_time()+4000000;
    while(atomic_load(&stage_done)!=wanted){
        CHECK(esp_timer_get_time()<deadline);vTaskDelay(1);
    }
}
static void qualify_actual_sample(unsigned cycle,int sender,int receiver){
    unsigned drops=atomic_load(&stamp_drops);
    atomic_store(&actual_mode,true);
    next_stage();
    char same[ROOM_MQTT_VALUE_CAP];memcpy(same,staged.sample.temperature,sizeof same);
    publish(sender,topic,same);receive_value(receiver,same);ping(sender);ping(receiver);
    publish(sender,topic,same);ping(sender);quiet(receiver);
    CHECK(atomic_load(&stamp_drops)==drops+1);
    /* Already routed real sample, then a new acquisition with identical bytes. */
    next_stage();
    atomic_store(&hold_seen,false);atomic_store(&hold_outbound,true);
    publish(sender,topic,same);ping(sender);quiet(receiver);CHECK(atomic_load(&hold_seen));
    next_stage();CHECK(!strcmp(same,staged.sample.temperature));
    atomic_store(&hold_outbound,false);
    publish(sender,topic,same);receive_value(receiver,same);ping(sender);ping(receiver);quiet(receiver);
    CHECK(atomic_load(&stamp_drops)==drops+2);
    /* Keep same acquisition and association, expire immutable captured deadline. */
    next_stage();
    atomic_store(&hold_seen,false);atomic_store(&hold_outbound,true);
    publish(sender,topic,same);ping(sender);quiet(receiver);CHECK(atomic_load(&hold_seen));
    atomic_store(&fixture_now_ms,(unsigned)staged.deadline);
    atomic_store(&hold_outbound,false);
    /* A second expired publication forces the old inflight store to be
     * examined too. Both are denied, with no new acquisition or identity. */
    publish(sender,topic,same);ping(sender);ping(receiver);quiet(receiver);
    CHECK(atomic_load(&stamp_drops)==drops+4);
    atomic_store(&actual_mode,false);
    printf("MQTT_ACTUAL_STORE_BINDING_OK cycle=%u drops=4\n",cycle);
}
void app_main(void){
    CHECK(esp_netif_init()==ESP_OK);
    CHECK(esp_event_loop_create_default()==ESP_OK);
    CHECK(mosq_broker_run(NULL)==MOSQ_ERR_INVAL);
    struct mosq_broker_config missing=cfg;missing.room_acl_cb=NULL;
    CHECK(mosq_broker_run(&missing)==MOSQ_ERR_INVAL);
    missing=cfg;missing.handle_connect_cb=NULL;
    CHECK(mosq_broker_run(&missing)==MOSQ_ERR_INVAL);
    puts("MQTT_RUNTIME_START_GATES_OK");
    start_gate=xSemaphoreCreateBinary();
    stopped_gate=xSemaphoreCreateBinary();
    CHECK(start_gate&&stopped_gate);
    CHECK(xTaskCreate(broker_task,"mqtt_fixture",12288,NULL,3,&broker_owner)==pdPASS);
    expect_listener_closed();
    size_t baseline=0;
    unsigned previous_sensor=0,previous_reader=0;
    for(unsigned cycle=1;cycle<=2;cycle++){
        qualify_allocation_failures(cycle);
        qualify_failed_start(cycle);
        qualify_idle_stop(cycle);
        atomic_store(&fixture_now_ms,cycle==1?100u:300u);
        CHECK(xSemaphoreGive(start_gate)==pdTRUE);
        unsigned rejected=atomic_load(&auth_no);
        connect_denied("fixture-sensor","fixture-sensor","synthetic-wrong");
        connect_denied("fixture-reader","fixture-sensor",fixture_password);
        connect_denied("fixture-anonymous",NULL,NULL);
        CHECK(atomic_load(&auth_no)>=rejected+2);
        printf("MQTT_LIFECYCLE_AUTH_OK cycle=%u\n",cycle);
        int receiver=connect_ok("fixture-reader"),sender=connect_ok("fixture-sensor");
        /* No subscription survives the preceding broker lifetime. */
        publish(sender,topic,"20.0");ping(sender);quiet(receiver);
        subscribe(receiver,topic,0);
        unsigned sid=atomic_load(&sensor_session),rid=atomic_load(&reader_session);
        CHECK(sid>previous_sensor&&rid>previous_reader&&sid!=rid);
        quiet(receiver);
        unsigned denied=atomic_load(&acl_no);
        publish(sender,other,"21.0");ping(sender);quiet(receiver);
        CHECK(atomic_load(&acl_no)>denied);
        unsigned expired_writes=atomic_load(&stale_write);
        publish(sender,topic,cycle==1?"18.1":"18.2");ping(sender);quiet(receiver);
        CHECK(atomic_load(&stale_write)==expired_writes+1);
        printf("MQTT_FRESHNESS_EXPIRED_WRITE_OK cycle=%u\n",cycle);
        if(cycle==2){
            expired_writes=atomic_load(&stale_write);
            publish(sender,topic,"21.5");ping(sender);quiet(receiver);
            CHECK(atomic_load(&stale_write)==expired_writes+1);
            puts("MQTT_FRESHNESS_RESTART_OLD_SAMPLE_DENIED");
        }
        unsigned expired_reads=atomic_load(&stale_read),routed=atomic_load(&expiry_routed);
        publish(sender,topic,cycle==1?"19.1":"19.2");ping(sender);quiet(receiver);
        CHECK(atomic_load(&expiry_routed)==routed+1);
        CHECK(atomic_load(&stale_read)==expired_reads+1);
        printf("MQTT_FRESHNESS_EXPIRED_OUTBOUND_OK cycle=%u\n",cycle);
        const char *value=cycle==1?"21.5":"22.5";
        publish(sender,topic,value);receive_value(receiver,value);
        ping(sender);ping(receiver);
        printf("MQTT_FRESHNESS_FRESH_DELIVERY_OK cycle=%u\n",cycle);
        printf("MQTT_LIFECYCLE_DELIVERY_OK cycle=%u\n",cycle);
        /* Hold an actual broker store before packet construction. The same
         * client ID and same value must not revive this old store. */
        atomic_store(&hold_seen,false);
        atomic_store(&hold_outbound,true);
        unsigned drops=atomic_load(&origin_drops);
        publish(sender,topic,value);ping(sender);quiet(receiver);
        CHECK(atomic_load(&hold_seen));
        /* Same authenticated identity, but a distinct connection lifetime. */
        int old=sender;
        if(cycle==1){packet(old,0xe0,NULL,0);expect_closed_client(old);sender=connect_ok("fixture-sensor");}
        else{sender=connect_ok("fixture-sensor");expect_closed_client(old);}
        atomic_store(&hold_outbound,false);
        publish(sender,topic,value);receive_value(receiver,value);ping(sender);ping(receiver);
        quiet(receiver);
        CHECK(atomic_load(&origin_drops)==drops+1);
        printf("MQTT_QUEUED_ORIGIN_REVOKED_OK cycle=%u\n",cycle);
        unsigned renewed=atomic_load(&sensor_session);
        CHECK(renewed>sid&&renewed>rid&&atomic_load(&reader_session)==rid);
        previous_sensor=renewed;previous_reader=rid;
        printf("MQTT_SESSION_RENEWAL_OK cycle=%u old=%u new=%u reader=%u\n",cycle,sid,renewed,rid);
        qualify_actual_sample(cycle,sender,receiver);
        /* Request from the supervising task, with no further MQTT traffic. */
        int64_t requested_at=esp_timer_get_time();
        atomic_store(&stop_requested,true);
        atomic_store(&stop_requested,true);
        CHECK(xSemaphoreTake(stopped_gate,pdMS_TO_TICKS(4000))==pdTRUE);
        int64_t elapsed=esp_timer_get_time()-requested_at;
        CHECK(elapsed>=0&&elapsed<=4000000);
        CHECK(atomic_load(&stop_hits)==2u*cycle);
        atomic_store(&stop_requested,false);
        printf("MQTT_OWNER_CONNECTED_STOP_OK cycle=%u elapsed_us=%lld\n",cycle,(long long)elapsed);
        expect_closed_client(receiver);
        expect_closed_client(sender);
        expect_listener_closed();
        printf("MQTT_LIFECYCLE_STOP_OK cycle=%u\n",cycle);
        size_t after=settled_heap(cycle);
        if(cycle==1)baseline=after;
        else{
            CHECK(baseline>0 && after+512u>=baseline);
            printf("MQTT_LIFECYCLE_HEAP_OK baseline=%u after=%u tolerance=512\n",(unsigned)baseline,(unsigned)after);
        }
    }
    CHECK(atomic_load(&auth_ok)==6 && atomic_load(&acl_write)==22 &&
        atomic_load(&acl_read)>=4 && atomic_load(&acl_sub)==2 && atomic_load(&stop_hits)==4);
    CHECK(atomic_load(&stale_write)==3 && atomic_load(&stale_read)==2 && atomic_load(&expiry_routed)==2);
    CHECK(atomic_load(&origin_drops)==2 && atomic_load(&stamp_drops)==8);
    puts("MQTT_LIFECYCLE_PASS");fflush(stdout);
    /* The worker is idle; no active broker. QEMU harness ends the fixture. */
}
