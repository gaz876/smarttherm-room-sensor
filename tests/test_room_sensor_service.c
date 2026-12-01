#include "room_sensor_service.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint64_t ms;
static bool locked,io_fail;
void portENTER_CRITICAL(portMUX_TYPE *m){assert(!locked);assert(!pthread_mutex_lock(m));locked=true;}
void portEXIT_CRITICAL(portMUX_TYPE *m){assert(locked);locked=false;assert(!pthread_mutex_unlock(m));}
int64_t esp_timer_get_time(void){assert(locked);return (int64_t)(1000u*ms);}
static uint64_t now(void *ctx){(void)ctx;assert(!locked);return ms;}
static bool tx(void *ctx,uint8_t c){(void)ctx;(void)c;assert(!locked);return !io_fail;}
static bool rx(void *ctx,uint8_t *p,size_t n){(void)ctx;assert(!locked);assert(n==6);p[0]=0x60;p[1]=0;p[2]=sht40_crc(p[0],p[1]);p[3]=0x80;p[4]=0;p[5]=sht40_crc(p[3],p[4]);return !io_fail;}
static void wait(void *ctx,uint32_t n){(void)ctx;assert(!locked);ms+=n;}
static const room_bus bus={NULL,tx,rx,wait,now};
static room_handoff_link bound(room_lease_link l){return (room_handoff_link){l.receiver_boot,l.sensor_boot,l.association};}
static void owner_step(room_sensor_service *s,room_mqtt_owner *o,room_handoff_idf *h){room_sensor_service_begin(s,o,h,ms);room_owner_poll(o,&bus);room_sensor_service_finish(s,o,h,ms);}
static void claim(room_handoff_idf *h,room_handoff_id id,uint8_t reply[56],uint64_t end){
    uint64_t got=1;assert(!room_handoff_idf_current(h,id,reply,56));
    reply[55]^=1;assert(!room_handoff_idf_claim(h,id,reply,56,&got)&&!got);reply[55]^=1;
    assert(room_handoff_idf_claim(h,id,reply,56,&got)&&got==end);
    assert(!room_handoff_idf_claim(h,id,reply,56,&got)&&!got);
    assert(room_handoff_idf_current(h,id,reply,56));
}
static void zero(const uint8_t *p,size_t n){for(size_t i=0;i<n;++i)assert(!p[i]);}
static void denied(room_handoff_idf *h,room_handoff_id id){uint8_t out[56];uint64_t end=1;memset(out,1,sizeof out);assert(!room_handoff_idf_take(h,id,&end,out));assert(!end);zero(out,sizeof out);}
static room_handoff_id issue(room_handoff_idf *h,room_exchange_receiver *r,uint64_t session,uint64_t ttl,uint8_t req[40]){room_handoff_id id;assert(room_exchange_issue(r,ms,ttl,req));assert(room_handoff_idf_submit(h,session,ms+ttl,req,40,&id));return id;}
int main(void){
    unsigned cases=0;
    for(unsigned mode=0;mode<16;++mode)for(unsigned offset=0;offset<16;++offset){
        ms=100+offset;io_fail=false;
        room_handoff_idf h=ROOM_HANDOFF_IDF_INITIALIZER;room_sensor_service s={0};room_mqtt_owner o;room_owner_init(&o);assert(room_owner_configure(&o,1000,0,ms));
        room_exchange_receiver r={0};room_lease_link link;assert(room_lease_init(&r.lease,7,3000,ms));assert(room_lease_bind(&r.lease,11,ms,&link));
        assert(room_handoff_idf_init(&h,3000));assert(!room_handoff_idf_open_bound(&h,1,(room_handoff_link){0}));assert(room_handoff_idf_open_bound(&h,1,bound(link)));
        uint8_t req[40],reply[56];uint64_t end;room_handoff_id id=issue(&h,&r,1,2000,req);
        if(mode==0){owner_step(&s,&o,&h);assert(room_handoff_idf_take(&h,id,&end,reply));assert(end==100+offset+1000);assert(room_exchange_receive(&r,ms,link,reply,sizeof reply));int32_t t;assert(room_exchange_temperature(&r,ms,link,&t)&&t==20626);denied(&h,id);claim(&h,id,reply,end);}
        if(mode==1){room_sensor_service_begin(&s,&o,&h,ms);assert(s.active);room_handoff_idf_close(&h,1);room_owner_poll(&o,&bus);room_sensor_service_finish(&s,&o,&h,ms);denied(&h,id);assert(!room_handoff_idf_open_bound(&h,1,bound(link)));}
        if(mode==2){room_sensor_service_begin(&s,&o,&h,ms);assert(s.active);room_sensor_service_invalidate(&s,&h);assert(room_owner_configure(&o,1000,1.0,ms));owner_step(&s,&o,&h);denied(&h,id);}
        if(mode==3){owner_step(&s,&o,&h);room_sensor_service_invalidate(&s,&h);assert(room_owner_recover(&o,ms));denied(&h,id);}
        if(mode==4){owner_step(&s,&o,&h);ms=100+offset+1000;denied(&h,id);}
        if(mode==5){room_sensor_service_begin(&s,&o,&h,ms);io_fail=true;room_owner_poll(&o,&bus);room_sensor_service_finish(&s,&o,&h,ms);denied(&h,id);assert(!s.active);}
        if(mode==6){room_sensor_service_begin(&s,&o,&h,ms);ms+=2000;room_owner_poll(&o,&bus);room_sensor_service_finish(&s,&o,&h,ms);denied(&h,id);}
        if(mode==7){room_sensor_service_begin(&s,&o,&h,ms);room_handoff_idf_close(&h,1);assert(room_lease_bind(&r.lease,11,ms,&link));assert(room_handoff_idf_open_bound(&h,2,bound(link)));room_handoff_id newer=issue(&h,&r,2,2000,req);owner_step(&s,&o,&h);denied(&h,id);assert(room_handoff_idf_take(&h,newer,&end,reply));assert(room_exchange_receive(&r,ms,link,reply,sizeof reply));}
        if(mode==8){room_handoff_idf_cancel(&h,id);req[23]^=1;assert(room_handoff_idf_submit(&h,1,ms+2000,req,40,&id));owner_step(&s,&o,&h);denied(&h,id);}
        if(mode==9){owner_step(&s,&o,&h);assert(room_handoff_idf_take(&h,id,&end,reply));assert(room_handoff_idf_submit(&h,1,ms+2000,req,40,&id));owner_step(&s,&o,&h);denied(&h,id);}
        if(mode>=10){
            owner_step(&s,&o,&h);assert(room_handoff_idf_take(&h,id,&end,reply));claim(&h,id,reply,end);
            if(mode==10)room_sensor_service_invalidate(&s,&h);
            if(mode==11)room_handoff_idf_close(&h,1);
            if(mode==12){assert(room_lease_bind(&r.lease,11,ms,&link));assert(room_handoff_idf_open_bound(&h,2,bound(link)));}
            if(mode==13)ms=end;
            if(mode==14){room_handoff_id other=issue(&h,&r,1,2000,req);assert(other.serial!=id.serial);}
            if(mode==15){room_handoff_idf_stop(&h);assert(!room_handoff_idf_open_bound(&h,2,bound(link)));}
            assert(!room_handoff_idf_current(&h,id,reply,56));assert(!room_handoff_idf_claim(&h,id,reply,56,&end)&&!end);
        }
        assert(!pthread_mutex_destroy(&h.lock));++cases;
    }
    ms=100;room_handoff_idf h=ROOM_HANDOFF_IDF_INITIALIZER;room_sensor_service s={0};room_mqtt_owner o;room_owner_init(&o);assert(room_owner_configure(&o,1000,0,ms));room_exchange_receiver r={0};room_lease_link link;assert(room_lease_init(&r.lease,7,3000,ms));assert(room_lease_bind(&r.lease,11,ms,&link));assert(room_handoff_idf_init(&h,3000));
    assert(room_handoff_idf_open(&h,1));uint8_t req[40],reply[56];room_handoff_id id=issue(&h,&r,1,2000,req);owner_step(&s,&o,&h);assert(!s.active&&!o.connected);denied(&h,id);
    room_handoff_idf_close(&h,1);assert(room_handoff_idf_open_bound(&h,2,bound(link)));id=issue(&h,&r,2,2000,req);owner_step(&s,&o,&h);assert(s.active);denied(&h,id);ms=1100;owner_step(&s,&o,&h);uint64_t end;assert(room_handoff_idf_take(&h,id,&end,reply));assert(room_exchange_receive(&r,ms,link,reply,sizeof reply));assert(end==2100);assert(!pthread_mutex_destroy(&h.lock));
    printf("ROOM_SENSOR_SERVICE_HOST_PASS cases=%u plus unbound/freshness boundaries\n",cases);return 0;
}
