/* Standalone synthetic FreeRTOS qualification, no network or device I/O. */
#include "room_mqtt_handoff_idf.h"
#include "esp_timer.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)){printf("MQTT_HANDOFF_FAIL line=%d\n",__LINE__);fflush(stdout);abort();} } while(0)
static room_handoff_idf channel=ROOM_HANDOFF_IDF_INITIALIZER;
static SemaphoreHandle_t start,done;
static struct {unsigned mode;uint64_t session,deadline;room_handoff_id id;bool ok;} job;
static uint64_t now_ms(void){int64_t raw=esp_timer_get_time();CHECK(raw>=0);return (uint64_t)raw/1000u;}
static void zero(const uint8_t *p,size_t n){for(size_t i=0;i<n;++i)CHECK(!p[i]);}
static void worker(void *arg){
    (void)arg;
    for(;;){
        CHECK(xSemaphoreTake(start,portMAX_DELAY)==pdTRUE);
        uint8_t req[40]={1},rep[56]={2};
        if(job.mode==0)job.ok=room_handoff_idf_submit(&channel,job.session,job.deadline,req,sizeof req,&job.id);
        else if(job.mode==1)job.ok=room_handoff_idf_complete(&channel,job.id,job.deadline,rep,sizeof rep);
        else {CHECK(xSemaphoreGive(done)==pdTRUE);vTaskDelete(NULL);return;}
        CHECK(xSemaphoreGive(done)==pdTRUE);
    }
}
static void launch(void){CHECK(xSemaphoreGive(start)==pdTRUE);}
static void wait_done(void){CHECK(xSemaphoreTake(done,pdMS_TO_TICKS(2000))==pdTRUE);}
void app_main(void){
    uint8_t req[40]={3},rep[56]={4},in[40],out[56];room_handoff_id id,other;uint64_t end;
    CHECK(!room_handoff_idf_open(&channel,1));CHECK(room_handoff_idf_init(&channel,10000));CHECK(!room_handoff_idf_init(&channel,10000));
    start=xSemaphoreCreateBinary();done=xSemaphoreCreateBinary();CHECK(start&&done);
    CHECK(xTaskCreate(worker,"handoff_worker",4096,NULL,3,NULL)==pdPASS);
    for(uint64_t s=1;s<=64;++s){
        CHECK(room_handoff_idf_open(&channel,s));
        uint64_t deadline=now_ms()+5000;job.mode=0;job.session=s;job.deadline=deadline;job.ok=false;job.id=(room_handoff_id){0};
        launch();bool local=room_handoff_idf_submit(&channel,s,deadline,req,sizeof req,&id);wait_done();
        CHECK(local!=job.ok);if(!local)id=job.id;
        CHECK(room_handoff_idf_begin(&channel,&other,&end,in)&&other.serial==id.serial&&end==deadline&&in[0]==(local?3:1));
        job.mode=1;job.id=id;job.deadline=deadline;job.ok=false;
        if(s%3==0){launch();wait_done();CHECK(job.ok);room_handoff_idf_close(&channel,s);}
        else if(s%3==1){room_handoff_idf_close(&channel,s);launch();wait_done();CHECK(!job.ok);}
        else{launch();room_handoff_idf_close(&channel,s);wait_done();}
        CHECK(!room_handoff_idf_take(&channel,id,&end,out)&&!end);zero(out,sizeof out);CHECK(!room_handoff_idf_open(&channel,s));
    }
    CHECK(room_handoff_idf_open(&channel,65));uint64_t deadline=now_ms()+5000;
    CHECK(room_handoff_idf_submit(&channel,65,deadline,req,sizeof req,&id));CHECK(room_handoff_idf_begin(&channel,&other,&end,in)&&in[0]==3);
    CHECK(room_handoff_idf_complete(&channel,id,deadline,rep,sizeof rep));CHECK(room_handoff_idf_take(&channel,id,&end,out)&&end==deadline&&out[0]==4);
    CHECK(!room_handoff_idf_take(&channel,id,&end,out));zero(out,sizeof out);
    deadline=now_ms()+100;CHECK(room_handoff_idf_submit(&channel,65,deadline,req,sizeof req,&id));CHECK(room_handoff_idf_begin(&channel,&other,&end,in));
    CHECK(room_handoff_idf_complete(&channel,id,deadline,rep,sizeof rep));while(now_ms()<deadline)vTaskDelay(1);
    CHECK(!room_handoff_idf_take(&channel,id,&end,out)&&!end);zero(out,sizeof out);
    room_handoff_idf_close(&channel,66);CHECK(!room_handoff_idf_open(&channel,66));CHECK(room_handoff_idf_open(&channel,67));
    job.mode=2;launch();wait_done();
    puts("MQTT_HANDOFF_FREERTOS_PASS rounds=64");fflush(stdout);
}
