#include "room_mqtt_exchange.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {uint64_t now;} mock;
static bool wr(void *p,uint8_t cmd){(void)p;return cmd==0x94||cmd==0xfd;}
static bool rd(void *p,uint8_t *f,size_t n){(void)p;assert(n==6);f[0]=0x60;f[1]=0;f[2]=sht40_crc(f[0],f[1]);f[3]=0x80;f[4]=0;f[5]=sht40_crc(f[3],f[4]);return true;}
static void wait_ms(void *p,uint32_t ms){((mock*)p)->now+=ms;}
static uint64_t now_ms(void *p){return ((mock*)p)->now;}
static void prepare(room_exchange_receiver *rx,room_mqtt_owner *o,room_lease_link *link,mock *m,
                    uint8_t req[ROOM_EXCHANGE_REQUEST_SIZE],uint8_t rep[ROOM_EXCHANGE_REPLY_SIZE],uint64_t ttl){
    *rx=(room_exchange_receiver){0};assert(room_lease_init(&rx->lease,1,100,0));assert(room_lease_bind(&rx->lease,1,0,link));
    room_owner_init(o);*m=(mock){100};assert(room_owner_configure(o,1000,0,m->now));assert(room_owner_bind(o,42,m->now));
    assert(room_exchange_issue(rx,0,ttl,req));room_lease_request q;room_owner_result result;
    assert(!room_exchange_begin(o,*link,41,m->now,500,req,ROOM_EXCHANGE_REQUEST_SIZE,&q));
    assert(room_exchange_begin(o,*link,42,m->now,500,req,ROOM_EXCHANGE_REQUEST_SIZE,&q));
    assert(!room_exchange_begin(o,*link,42,m->now,500,req,ROOM_EXCHANGE_REQUEST_SIZE,&q));
    q=(room_lease_request){*link,1};room_bus bus={m,wr,rd,wait_ms,now_ms};room_owner_poll(o,&bus);
    assert(room_owner_take(o,42,1,m->now,&result));
    assert(room_exchange_reply(o,*link,42,q,&result,m->now,rep));
}
int main(void){
    unsigned cases=0;
    for(unsigned mode=0;mode<10;mode++)for(uint64_t ttl=1;ttl<=8;ttl++)for(uint64_t delay=0;delay<=12;delay++){
        room_exchange_receiver rx;room_mqtt_owner o;room_lease_link link,active;mock m;
        uint8_t req[ROOM_EXCHANGE_REQUEST_SIZE],rep[ROOM_EXCHANGE_REPLY_SIZE];int32_t value;
        prepare(&rx,&o,&link,&m,req,rep,ttl);active=link;size_t n=sizeof rep;
        switch(mode){
            case 0:break;
            case 1:assert(room_lease_init(&rx.lease,2,100,0));assert(room_lease_bind(&rx.lease,1,0,&active));assert(room_exchange_issue(&rx,0,ttl,req));break;
            case 2:assert(room_lease_bind(&rx.lease,2,0,&active));assert(room_exchange_issue(&rx,0,ttl,req));break;
            case 3:assert(room_lease_bind(&rx.lease,1,0,&active));assert(room_exchange_issue(&rx,0,ttl,req));break;
            case 4:assert(room_exchange_issue(&rx,0,ttl,req));break;
            case 5:active.sensor_boot++;break;
            case 6:rep[5]=1;break;
            case 7:--n;break;
            case 8:memset(rep+40,0,8);break;
            case 9:memset(rep+48,255,4);break;
        }
        bool expected=mode==0&&delay<ttl;
        assert(room_exchange_receive(&rx,delay,active,rep,n)==expected);
        assert(room_exchange_temperature(&rx,delay,active,&value)==expected);
        if(expected)assert(value>=-50000&&value<=50000);else assert(!value);
        assert(!room_exchange_receive(&rx,delay,active,rep,n));
        assert(!room_exchange_temperature(&rx,delay>ttl?delay:ttl,active,&value)&&!value);++cases;
    }
    room_exchange_receiver rx;room_mqtt_owner o;room_lease_link link;mock m;
    uint8_t req[ROOM_EXCHANGE_REQUEST_SIZE],rep[ROOM_EXCHANGE_REPLY_SIZE];prepare(&rx,&o,&link,&m,req,rep,8);
    for(size_t n=0;n<sizeof rep;n++)assert(!room_exchange_receive(&rx,0,link,rep,n));
    assert(room_exchange_receive(&rx,0,link,rep,sizeof rep));int32_t v;
    assert(room_exchange_temperature(&rx,0,link,&v)&&v==20626);
    room_lease_disconnect(&rx.lease,link,0);assert(!room_exchange_temperature(&rx,0,link,&v));
    printf("MQTT_EXCHANGE_PASS cases=%u\n",cases);return 0;
}
