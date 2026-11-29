/* Isolated QEMU-only loopback fixture, never linked into sensor firmware.
 * Synthetic identities and samples only. No physical network or controller.
 * Two orderly owner-task stop/restart cycles; not an external stop API. */
#include "mosq_broker.h"
#include "mosquitto_plugin.h"
#include "room_mqtt_policy.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_heap_trace.h"
#include <inttypes.h>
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
static atomic_bool stop_armed;
static TaskHandle_t broker_owner;
static SemaphoreHandle_t start_gate,stopped_gate;
/* Bounded static trace buffer outside measurement windows. */
enum { TRACE_CAPACITY=512 };
static heap_trace_record_t trace_records[TRACE_CAPACITY];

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
static int authorize(const char *user,const char *id,const char *requested,
                     const void *payload,uint32_t len,uint8_t qos,bool retain,int access){
    room_mqtt_op op;
    switch(access){
        case MOSQ_ACL_READ: op=ROOM_MQTT_DELIVER;break;
        case MOSQ_ACL_WRITE: op=ROOM_MQTT_SEND;break;
        case MOSQ_ACL_SUBSCRIBE: op=ROOM_MQTT_SUBSCRIBE;break;
        default: atomic_fetch_add(&acl_no,1u);return MOSQ_ERR_ACL_DENIED;
    }
    /* The fixed synthetic time interval qualifies ACL routing ONLY.
     * Real sample age, delivery-time expiry and session binding remain open. */
    bool ok=requested&&(!len||payload)&&room_mqtt_policy_allow(role_for(user,id),op,
        (room_mqtt_span){topic,sizeof topic-1},(room_mqtt_span){requested,strlen(requested)},
        qos,retain,len,0,1);
    if(!ok){atomic_fetch_add(&acl_no,1u);return MOSQ_ERR_ACL_DENIED;}
    /* Local fixture intent only, never a payload command. The callback runs
     * synchronously in the broker owner; no cross-task access to native run. */
    if(op==ROOM_MQTT_SEND && atomic_exchange(&stop_armed,false)){
        CHECK(xTaskGetCurrentTaskHandle()==broker_owner);
        atomic_fetch_add(&stop_hits,1u);
        mosq_broker_stop();
        return MOSQ_ERR_ACL_DENIED;
    }
    if(op==ROOM_MQTT_DELIVER)atomic_fetch_add(&acl_read,1u);
    if(op==ROOM_MQTT_SEND)atomic_fetch_add(&acl_write,1u);
    if(op==ROOM_MQTT_SUBSCRIBE)atomic_fetch_add(&acl_sub,1u);
    return 0;
}
static struct mosq_broker_config cfg={
    .host="127.0.0.1",.port=PORT,.handle_connect_cb=authenticate,.room_acl_cb=authorize
};
static void broker_task(void *unused){
    (void)unused;
    for(;;){
        CHECK(xSemaphoreTake(start_gate,portMAX_DELAY)==pdTRUE);
        CHECK(mosq_broker_run(&cfg)==MOSQ_ERR_SUCCESS);
        CHECK(!atomic_load(&stop_armed));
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
static void trace_report(unsigned cycle){
    CHECK(heap_trace_stop()==ESP_OK);
    heap_trace_summary_t summary={0};
    CHECK(heap_trace_summary(&summary)==ESP_OK);
    size_t count=heap_trace_get_count();
    CHECK(count<=TRACE_CAPACITY && count==summary.count);
    printf("MQTT_HEAP_TRACE_SUMMARY cycle=%u count=%u high=%u overflow=%u alloc=%u free=%u\n",
        cycle,(unsigned)count,(unsigned)summary.high_water_mark,(unsigned)summary.has_overflowed,
        (unsigned)summary.total_allocations,(unsigned)summary.total_frees);
    size_t bytes=0;
    for(size_t i=0;i<count;i++){
        heap_trace_record_t record={0};
        CHECK(heap_trace_get(i,&record)==ESP_OK);
        if(!record.address||record.freed)continue;
        bytes+=record.size;
        printf("MQTT_HEAP_TRACE_RECORD cycle=%u size=%u pcs=",cycle,(unsigned)record.size);
        for(unsigned j=0;j<CONFIG_HEAP_TRACING_STACK_DEPTH;j++)
            printf("%s%08" PRIxPTR,j?",":"",(uintptr_t)record.alloced_by[j]);
        puts("");
    }
    printf("MQTT_HEAP_TRACE_END cycle=%u bytes=%u\n",cycle,(unsigned)bytes);
    fflush(stdout);
    CHECK(!summary.has_overflowed);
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
    CHECK(heap_trace_init_standalone(trace_records,TRACE_CAPACITY)==ESP_OK);
    size_t baseline=0;
    for(unsigned cycle=1;cycle<=2;cycle++){
        CHECK(heap_trace_start(HEAP_TRACE_LEAKS)==ESP_OK);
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
        quiet(receiver);
        unsigned denied=atomic_load(&acl_no);
        publish(sender,other,"21.0");ping(sender);quiet(receiver);
        CHECK(atomic_load(&acl_no)>denied);
        const char *value=cycle==1?"21.5":"22.5";
        publish(sender,topic,value);receive_value(receiver,value);
        ping(sender);ping(receiver);
        printf("MQTT_LIFECYCLE_DELIVERY_OK cycle=%u\n",cycle);
        /* Arm a purely local test intent; the next allowed write enters
         * the owner's callback. No protocol field requests broker stop. */
        atomic_store(&stop_armed,true);
        publish(sender,topic,"23.0");
        CHECK(xSemaphoreTake(stopped_gate,pdMS_TO_TICKS(10000))==pdTRUE);
        CHECK(atomic_load(&stop_hits)==cycle);
        expect_closed_client(receiver);
        expect_closed_client(sender);
        expect_listener_closed();
        printf("MQTT_LIFECYCLE_STOP_OK cycle=%u\n",cycle);
        size_t after=settled_heap(cycle);
        trace_report(cycle);
        if(cycle==1)baseline=after;
        else{
            CHECK(baseline>0 && after+512u>=baseline);
            printf("MQTT_LIFECYCLE_HEAP_OK baseline=%u after=%u tolerance=512\n",(unsigned)baseline,(unsigned)after);
        }
    }
    CHECK(atomic_load(&auth_ok)==4 && atomic_load(&acl_write)==4 &&
        atomic_load(&acl_read)>=2 && atomic_load(&acl_sub)==2 && atomic_load(&stop_hits)==2);
    puts("MQTT_LIFECYCLE_PASS");fflush(stdout);
    /* The worker is idle; no active broker. QEMU harness ends the fixture. */
}
