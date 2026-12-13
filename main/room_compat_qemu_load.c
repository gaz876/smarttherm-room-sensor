/* QEMU-only synthetic work during native signed OTA. Never admits sockets,
 * real certificates, actual Wi-Fi, or real SmartTherm command traffic. */
#include "sdkconfig.h"
#if CONFIG_ROOM_WIFI_HMAC_KEY_ID != -1 || !defined(CONFIG_ROOM_OTA_QEMU_FIXTURE)
#error "not a deployable profile"
#endif
#include "smart_mqtt.h"
#include "room_compat_policy.h"
#include "room_buderus.h"
#include "room_wire.h"
#include "room_admin_policy.h"
#include "room_runtime.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) {puts("ST_COMPAT_LOAD_FAIL");fflush(stdout);abort();} } while(0)
static const smart_mqtt_cfg cfg={"Lab_1","synthetic-username","synthetic-pass-41"};
static uint8_t frame[256],resp[SMART_MQTT_REPLY_CAP];
static room_cloud_queue queue;
static room_buderus cache;
static char json[512];
static size_t append(size_t i,const char *s) {
    size_t n=strlen(s);
    CHECK(i+2+n<=sizeof frame);
    frame[i++]=(uint8_t)(n>>8);frame[i++]=(uint8_t)n;
    memcpy(frame+i,s,n);return i+n;
}
static smart_mqtt_result rx(smart_mqtt *m,uint8_t kind,size_t n,smart_mqtt_telemetry cb,void *arg) {
    size_t response=0;
    CHECK(n>1 && n-2<128u);
    frame[0]=kind;frame[1]=(uint8_t)(n-2u);
    return smart_mqtt_rx(m,&cfg,frame,n,resp,&response,cb,arg);
}
static void telemetry(void *arg,const char *topic,size_t topic_len,const char *payload,size_t n,bool retain_requested) {
    (void)retain_requested;
    uint64_t now=*(const uint64_t *)arg;
    CHECK(room_buderus_feed(&cache,cache.session,now,topic,topic_len,payload,n,false));
}
static void pub(smart_mqtt *m,const char *topic,const char *val,uint64_t t) {
    size_t n=append(2,topic),len=strlen(val);
    memcpy(frame+n,val,len);
    CHECK(rx(m,0x31,n+len,telemetry,&t)==SMART_MQTT_OK);
}
static void load(void *arg) {
    (void)arg;
    room_cloud_init(&queue);
    CHECK(room_cloud_enable(&queue,true,1));
    for (unsigned i=1;i<=128;i++) {
        const uint64_t now=(uint64_t)i*60000u;
        room_settings settings;
        CHECK(room_admin_post("https://room.invalid","room.invalid","https://room.invalid","1"));
        CHECK(!room_admin_post("https://room.invalid","room.invalid","https://other.invalid","1"));
        CHECK(room_admin_settings("10\n0",4,&settings));
        smart_mqtt session={0};
        memcpy(frame+2,"\x00\x04""MQTT""\x04\xe6\x00\x3c",10);
        size_t n=append(12,cfg.id);
        n=append(n,"aha/Lab_1/avty_t");
        n=append(n,"offline");n=append(n,cfg.username);n=append(n,cfg.password);
        CHECK(rx(&session,0x10,n,NULL,NULL)==SMART_MQTT_OK && session.connected);
        CHECK(room_buderus_bind(&cache,cfg.id,i,now));
        frame[2]=0;frame[3]=1;n=append(4,"aha/Lab_1/Lab_1_Tindoor/cmd_t");frame[n++]=0;
        CHECK(rx(&session,0x82,n,NULL,NULL)==SMART_MQTT_OK && session.subscribed);
        pub(&session,"aha/Lab_1/avty_t","online",now);
        pub(&session,"aha/Lab_1/Lab_1_OT/stat_t","ON",now);
        pub(&session,"aha/Lab_1/Lab_1_BoilerT/stat_t","43.125",now);
        const sht40_sample fake={.temperature=21.125,.humidity=47,.measured_ms=now,.valid=true};
        char value[16]={0};
        CHECK(room_compat_value(&fake,ROOM_OK,now,now-1,0,10000u,value,sizeof value));
        CHECK(!strcmp(value,"21125"));
        CHECK(smart_mqtt_temperature(&session,&cfg,value,strlen(value),frame,sizeof frame)>0);
        CHECK(!room_compat_value(&fake,ROOM_OK,now+2500,now-1,0,10000u,value,sizeof value));
        CHECK(!room_compat_value(&fake,ROOM_IO_ERROR,now,now-1,0,10000u,value,sizeof value));
        CHECK(room_cloud_capture(&queue,now,ROOM_OK,&fake));
        if (i%2u==0) {
            room_cloud_record record;
            CHECK(room_cloud_take(&queue,now,true,&record));
            int32_t b[ROOM_BOILER_COUNT]={0};
            const uint32_t mask=room_buderus_read(&cache,now,65000,b);
            CHECK(mask==1 && b[ROOM_FLOW]==43125);
            CHECK(room_wire(&record,"bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb",mask,b,json,sizeof json)>0);
            CHECK(room_cloud_finish(&queue,now,record.sequence,ROOM_CLOUD_ACK,0));
        }
        CHECK(room_buderus_clear(&cache,i));
        int32_t fields[ROOM_BOILER_COUNT];
        CHECK(!room_buderus_read(&cache,now,65000,fields));
        CHECK(rx(&session,0xe0,2,NULL,NULL)==SMART_MQTT_DISCONNECT && !session.connected);
        sht40_sample actual;
        room_settings_result state;
        (void)room_runtime_snapshot(&actual,&state); /* actual separate owner */
        vTaskDelay(pdMS_TO_TICKS(20)?pdMS_TO_TICKS(20):1);
    }
    const uint32_t caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
    printf("ST_COMPAT_LOAD_PASS ops=128 heap_min=%zu largest=%zu stack_free=%u drops=%u\n",
           heap_caps_get_minimum_free_size(caps),heap_caps_get_largest_free_block(caps),
           (unsigned)uxTaskGetStackHighWaterMark(NULL),(unsigned)queue.dropped);
    fflush(stdout);
    vTaskDelete(NULL);
}
void room_compat_qemu_start(void) {
    CHECK(xTaskCreate(load,"compat_load",4608,NULL,2,NULL)==pdPASS);
}
