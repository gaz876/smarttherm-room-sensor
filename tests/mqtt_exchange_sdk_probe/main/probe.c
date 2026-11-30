/* Disposable, isolated ESP32-C3 QEMU exchange fixture. No production
 * credentials, physical I2C, LAN, controller or heating. Both peer roles
 * share this emulator's reserved boot epoch; actual device binding is open. */
#include "mosq_broker.h"
#include "mosquitto_plugin.h"
#include "room_mqtt_exchange.h"
#include "room_mqtt_store_binding.h"
#include "room_boot_nvs.h"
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

#define CHECK(x) do{if(!(x)){printf("MQTT_EXCHANGE_FAIL line=%d\n",__LINE__);fflush(stdout);abort();}}while(0)
enum {PORT=18883,BODY_CAP=127};
static const char request_topic[]="fixture/room/v1/request";
static const char reply_topic[]="fixture/room/v1/reply";
static const char fixture_password[]="synthetic-fixture-only";
static atomic_uint reader_session,sensor_session;
static atomic_bool stop_requested;
static TaskHandle_t broker_owner;
static SemaphoreHandle_t stopped,lock;
static uint64_t now_ms(void){int64_t t=esp_timer_get_time();CHECK(t>=0);return (uint64_t)t/1000;}
static int role(const char *id,const char *user){
    if(!id||!user||strcmp(id,user))return 0;
    if(!strcmp(id,"fixture-reader"))return 1;
    if(!strcmp(id,"fixture-sensor"))return 2;
    return 0;
}
static int authenticate(const char *id,const char *user,const char *pw,int len){
    return role(id,user)&&pw&&len==(int)sizeof fixture_password-1&&
        !memcmp(pw,fixture_password,sizeof fixture_password-1)?0:MOSQ_ERR_AUTH;
}
static unsigned live(unsigned who){return atomic_load(who==1?&reader_session:&sensor_session);}
static int authorize(uint64_t session,const char *user,const char *id,const char *topic,
                     const void *payload,uint32_t len,uint8_t qos,bool retain,int access){
    CHECK(xTaskGetCurrentTaskHandle()==broker_owner);
    unsigned who=(unsigned)role(id,user);
    if(!who||!session||session>UINT32_MAX||!topic||qos||retain)return MOSQ_ERR_ACL_DENIED;
    bool request=!strcmp(topic,request_topic),reply=!strcmp(topic,reply_topic);
    if(!request&&!reply)return MOSQ_ERR_ACL_DENIED;
    unsigned sender=request?1u:2u,receiver=request?2u:1u;
    if(access==MOSQ_ACL_SUBSCRIBE&&who==receiver&&!len){
        atomic_store(who==1?&reader_session:&sensor_session,(unsigned)session);return 0;
    }
    if(session!=live(who)||!payload||len!=(request?ROOM_EXCHANGE_REQUEST_SIZE:ROOM_EXCHANGE_REPLY_SIZE))return MOSQ_ERR_ACL_DENIED;
    if((access==MOSQ_ACL_WRITE&&who==sender)||(access==MOSQ_ACL_READ&&who==receiver))return 0;
    return MOSQ_ERR_ACL_DENIED;
}
/* Trusted staging takes place outside the broker callback. The mutex protects
 * copied data, never a pointer to the measurement owner or receiver state. */
typedef struct {
    uint64_t serial,deadline;
    unsigned sender,source,destination;
    size_t len;
    bool consumed;
    uint8_t bytes[ROOM_EXCHANGE_REPLY_SIZE];
} gate_state;
static gate_state gate;
static void enter(void){CHECK(xSemaphoreTake(lock,pdMS_TO_TICKS(1000))==pdTRUE);}
static void leave(void){CHECK(xSemaphoreGive(lock)==pdTRUE);}
static void stage(unsigned sender,const void *p,size_t n,uint64_t deadline){
    CHECK((sender==1&&n==ROOM_EXCHANGE_REQUEST_SIZE)||(sender==2&&n==ROOM_EXCHANGE_REPLY_SIZE));
    enter();CHECK(gate.serial<UINT64_MAX&&now_ms()<deadline);
    gate.serial++;gate.deadline=deadline;gate.sender=sender;gate.source=live(sender);
    gate.destination=live(3u-sender);gate.len=n;gate.consumed=false;
    CHECK(gate.source&&gate.destination&&gate.source!=gate.destination);
    memcpy(gate.bytes,p,n);leave();
}
static bool matches(uint64_t session,const void *p,uint32_t n){
    return gate.serial&&gate.source==session&&gate.source==live(gate.sender)&&
        gate.destination==live(3u-gate.sender)&&p&&gate.len==n&&
        now_ms()<gate.deadline&&!memcmp(gate.bytes,p,n);
}
bool room_mosq_capture_sample(uint64_t session,const void *p,uint32_t n,uint64_t stamp[6]){
    CHECK(xTaskGetCurrentTaskHandle()==broker_owner);enter();
    bool ok=!gate.consumed&&matches(session,p,n);
    if(ok){gate.consumed=true;stamp[0]=3;stamp[1]=gate.source;stamp[2]=gate.destination;
        stamp[3]=gate.serial;stamp[4]=gate.deadline;stamp[5]=gate.len;}
    leave();return ok;
}
bool room_mosq_sample_current(uint64_t session,const void *p,uint32_t n,const uint64_t stamp[6]){
    CHECK(xTaskGetCurrentTaskHandle()==broker_owner);enter();
    bool ok=gate.consumed&&matches(session,p,n)&&stamp[0]==3&&stamp[1]==gate.source&&
        stamp[2]==gate.destination&&stamp[3]==gate.serial&&stamp[4]==gate.deadline&&stamp[5]==gate.len;
    leave();return ok;
}
static bool owner_stop(void){CHECK(xTaskGetCurrentTaskHandle()==broker_owner);return atomic_load(&stop_requested);}
static struct mosq_broker_config cfg={
    .host="127.0.0.1",.port=PORT,.handle_connect_cb=authenticate,.room_acl_cb=authorize,.room_stop_requested_cb=owner_stop
};
static void broker_task(void *unused){
    (void)unused;CHECK(mosq_broker_run(&cfg)==MOSQ_ERR_SUCCESS);
    CHECK(atomic_load(&stop_requested));CHECK(xSemaphoreGive(stopped)==pdTRUE);vTaskDelete(NULL);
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
typedef struct {uint64_t now;} mock;
static bool wr(void *p,uint8_t c){(void)p;return c==0x94||c==0xfd;}
static bool rd(void *p,uint8_t *f,size_t n){
    (void)p;CHECK(n==6);f[0]=0x60;f[1]=0;f[2]=sht40_crc(f[0],f[1]);
    f[3]=0x80;f[4]=0;f[5]=sht40_crc(f[3],f[4]);return true;
}
static void wait_ms(void *p,uint32_t ms){vTaskDelay(pdMS_TO_TICKS(ms)+1);((mock*)p)->now+=ms;}
static uint64_t sample_now(void *p){return ((mock*)p)->now;}
static uint64_t boot(void){
    CHECK(nvs_flash_init()==ESP_OK);room_boot_store store=room_boot_nvs_store();
    uint8_t b[ROOM_BOOT_RECORD_SIZE];size_t n=sizeof b;nvs_handle_t h;
    CHECK(nvs_open("room_boot",NVS_READWRITE,&h)==ESP_OK);
    esp_err_t err=nvs_get_blob(h,"epoch",b,&n);nvs_close(h);
    uint64_t epoch=0;
    if(err==ESP_ERR_NVS_NOT_FOUND){
        CHECK(!room_boot_reserve(&store,&epoch)&&!epoch);
        room_boot_record(0,b);CHECK(store.commit(store.ctx,b,sizeof b));
    }else CHECK(err==ESP_OK&&n==sizeof b);
    CHECK(room_boot_reserve(&store,&epoch)&&epoch>=1&&epoch<=2);return epoch;
}
static void old_reply(bool write,uint8_t data[ROOM_EXCHANGE_REPLY_SIZE]){
    nvs_handle_t h;CHECK(nvs_open("room_fixture",write?NVS_READWRITE:NVS_READONLY,&h)==ESP_OK);
    size_t n=ROOM_EXCHANGE_REPLY_SIZE;
    if(write){CHECK(nvs_set_blob(h,"oldreply",data,n)==ESP_OK);CHECK(nvs_commit(h)==ESP_OK);}
    else CHECK(nvs_get_blob(h,"oldreply",data,&n)==ESP_OK&&n==ROOM_EXCHANGE_REPLY_SIZE);
    nvs_close(h);
}
void app_main(void){
    uint64_t epoch=boot();CHECK(esp_netif_init()==ESP_OK);CHECK(esp_event_loop_create_default()==ESP_OK);
    stopped=xSemaphoreCreateBinary();lock=xSemaphoreCreateMutex();CHECK(stopped&&lock);
    CHECK(xTaskCreate(broker_task,"exchange_broker",12288,NULL,3,&broker_owner)==pdPASS);
    int reader=connect_ok("fixture-reader"),sensor=connect_ok("fixture-sensor");
    subscribe(reader,reply_topic,0);subscribe(sensor,request_topic,0);
    unsigned sid=live(2),rid=live(1);CHECK(sid&&rid&&sid!=rid);
    room_exchange_receiver rx={0};room_lease_link trusted;room_mqtt_owner owner;room_owner_init(&owner);
    uint64_t start=now_ms();CHECK(room_lease_init(&rx.lease,epoch,8000,start));
    CHECK(room_lease_bind(&rx.lease,epoch,start,&trusted));
    uint8_t request[ROOM_EXCHANGE_REQUEST_SIZE],received_req[ROOM_EXCHANGE_REQUEST_SIZE];
    uint8_t response[ROOM_EXCHANGE_REPLY_SIZE],received_rep[ROOM_EXCHANGE_REPLY_SIZE],previous[ROOM_EXCHANGE_REPLY_SIZE];
    CHECK(room_exchange_issue(&rx,start,8000,request));
    if(epoch==2){
        old_reply(false,previous);int32_t absent;
        CHECK(!room_exchange_receive(&rx,now_ms(),trusted,previous,sizeof previous));
        CHECK(!room_exchange_temperature(&rx,now_ms(),trusted,&absent));
        puts("MQTT_EXCHANGE_PREVIOUS_BOOT_DENIED");
    }
    stage(1,request,sizeof request,rx.lease.deadline);
    publish_bytes(reader,request_topic,request,sizeof request);
    receive_bytes(sensor,request_topic,received_req,sizeof received_req);
    CHECK(!memcmp(request,received_req,sizeof request));
    mock m={now_ms()};CHECK(room_owner_configure(&owner,10000,0,m.now));
    CHECK(room_owner_bind(&owner,sid,m.now));room_lease_request q;
    CHECK(room_exchange_begin(&owner,trusted,sid,m.now,5000,received_req,sizeof received_req,&q));
    room_bus bus={&m,wr,rd,wait_ms,sample_now};room_owner_poll(&owner,&bus);
    room_owner_result result;CHECK(room_owner_take(&owner,sid,q.ticket,m.now,&result));
    CHECK(room_exchange_reply(&owner,trusted,sid,q,&result,m.now,response));
    room_store_stamp stamp;size_t n=strlen(result.sample.temperature);
    CHECK(room_store_capture(&owner,&result,sid,result.sample.temperature,n,m.now,&stamp));
    CHECK(room_store_current(&owner,&result,&stamp,sid,result.sample.temperature,n,m.now));
    uint64_t deadline=stamp.deadline<rx.lease.deadline?stamp.deadline:rx.lease.deadline;
    stage(2,response,sizeof response,deadline);publish_bytes(sensor,reply_topic,response,sizeof response);
    receive_bytes(reader,reply_topic,received_rep,sizeof received_rep);
    CHECK(!memcmp(response,received_rep,sizeof response));
    CHECK(room_exchange_receive(&rx,now_ms(),trusted,received_rep,sizeof received_rep));
    int32_t milli;CHECK(room_exchange_temperature(&rx,now_ms(),trusted,&milli)&&milli==20626);
    CHECK(!room_exchange_receive(&rx,now_ms(),trusted,received_rep,sizeof received_rep));
    if(epoch==1)old_reply(true,received_rep);
    else CHECK(memcmp(previous,received_rep,sizeof received_rep));
    printf("MQTT_EXCHANGE_ROUNDTRIP_OK epoch=%llu\n",(unsigned long long)epoch);
    while(now_ms()<rx.lease.deadline)vTaskDelay(1);
    CHECK(!room_exchange_temperature(&rx,now_ms(),trusted,&milli)&&!milli);
    printf("MQTT_EXCHANGE_LEASE_EXPIRED_OK epoch=%llu\n",(unsigned long long)epoch);
    atomic_store(&stop_requested,true);CHECK(xSemaphoreTake(stopped,pdMS_TO_TICKS(4000))==pdTRUE);
    CHECK(close(reader)==0&&close(sensor)==0);fflush(stdout);
    if(epoch==1)esp_restart();
    puts("MQTT_EXCHANGE_RESET_QEMU_PASS");fflush(stdout);
}
