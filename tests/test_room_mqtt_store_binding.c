#include "room_mqtt_store_binding.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {uint64_t now;bool bad;} bus_state;
static bool wr(void *p,uint8_t c){(void)p;return c==0x94||c==0xfd;}
static bool rd(void *p,uint8_t *f,size_t n){bus_state *s=p;assert(n==6);f[0]=0x60;f[1]=0;f[2]=sht40_crc(f[0],f[1]);f[3]=0x80;f[4]=0;f[5]=sht40_crc(f[3],f[4]);if(s->bad)f[5]^=1;return true;}
static void wait_ms(void *p,uint32_t ms){((bus_state*)p)->now+=ms;}
static uint64_t now_ms(void *p){return ((bus_state*)p)->now;}
static room_owner_result acquire(room_mqtt_owner *o,bus_state *s,uint64_t a,uint64_t t,uint64_t ttl){
    room_bus b={s,wr,rd,wait_ms,now_ms};room_owner_result r;
    assert(room_owner_request(o,a,t,s->now,ttl));room_owner_poll(o,&b);
    assert(room_owner_take(o,a,t,s->now,&r));return r;
}
int main(void){
    unsigned cases=0;
    for(unsigned mode=0;mode<10;++mode)
    for(unsigned delay=0;delay<7;++delay)
    for(unsigned ttl=20;ttl<=1000;ttl+=140){
        room_mqtt_owner o;room_owner_init(&o);bus_state s={100,false};
        assert(room_owner_configure(&o,1000,0,s.now));assert(room_owner_bind(&o,1,s.now));
        room_owner_result a=acquire(&o,&s,1,1,ttl);size_t n=strlen(a.sample.temperature);room_store_stamp x,z;
        assert(!room_store_capture(&o,&a,2,a.sample.temperature,n,s.now,&z));assert(!z.association);
        assert(!room_store_capture(&o,&a,1,a.sample.temperature,n+1,s.now,&z));
        assert(!room_store_capture(&o,&a,1,"0",1,s.now,&z));
        assert(room_store_capture(&o,&a,1,a.sample.temperature,n,s.now,&x));
        assert(!room_store_capture(&o,&a,1,a.sample.temperature,n,s.now,&z)&&!z.association);
        assert(room_store_current(&o,&a,&x,1,a.sample.temperature,n,s.now));
        room_owner_result b=a;room_store_stamp y=x;
        switch(mode){
            case 0: ++y.association;break;
            case 1: ++y.ticket;break;
            case 2: ++y.settings;break;
            case 3: ++y.acquisition;break;
            case 4: ++y.deadline;break;
            case 5: s.now=x.deadline;break;
            case 6: assert(room_owner_configure(&o,1000,0,s.now));b=acquire(&o,&s,1,2,ttl);assert(!strcmp(a.sample.temperature,b.sample.temperature));assert(room_store_capture(&o,&b,1,b.sample.temperature,n,s.now,&z));break;
            case 7: room_owner_disconnect(&o,1,s.now);assert(room_owner_bind(&o,2,s.now));break;
            case 8: s.now=1100;s.bad=true;{room_bus bus={&s,wr,rd,wait_ms,now_ms};room_owner_poll(&o,&bus);}break;
            case 9: assert(!room_store_current(&o,&a,&x,1,"0",1,s.now));assert(!room_store_current(&o,&a,&x,2,a.sample.temperature,n,s.now));break;
        }
        s.now+=delay;
        if(mode!=9)assert(!room_store_current(&o,&b,&y,1,a.sample.temperature,n,s.now));
        else assert(room_store_current(&o,&a,&x,1,a.sample.temperature,n,s.now)==(s.now<x.deadline));
        ++cases;
    }
    printf("MQTT_STORE_BINDING_PASS cases=%u\n",cases);return 0;
}
