#include "room_mqtt_owner.h"
#include <assert.h>
#include <stdio.h>
typedef struct {uint64_t now; unsigned starts; bool corrupt,io,rollback;} mock;
static bool wr(void *p,uint8_t cmd){mock *h=p;if(cmd==0xfd)++h->starts;return !h->io;}
static bool rd(void *p,uint8_t *f,size_t n){mock *h=p;assert(n==6);f[0]=0x60;f[1]=0;f[2]=sht40_crc(f[0],f[1]);f[3]=0x80;f[4]=0;f[5]=sht40_crc(f[3],f[4]);if(h->corrupt)f[5]^=1;if(h->rollback)h->now=0;return true;}
static void wait_ms(void *p,uint32_t ms){((mock*)p)->now+=ms;}
static uint64_t now_ms(void *p){return ((mock*)p)->now;}
static room_bus make_bus(mock *m){return (room_bus){m,wr,rd,wait_ms,now_ms};}
static void setup(room_mqtt_owner *o,mock *h){*h=(mock){0};room_owner_init(o);assert(room_owner_configure(o,1000,0,0));assert(room_owner_bind(o,1,0));}
int main(void){
    unsigned cases=0;
    const uint64_t offsets[]={12,100,500,999,1000},ttls[]={1,10,11,100,500,1000,2000},delays[]={0,1,99,500,990,1000};
    /* New identity-specific matrix: every copied result must be rejected after reconfiguration,
       reconnect, newer request, expiry or any new acquisition attempt. */
    for(unsigned mode=0;mode<5;++mode)
    for(size_t i=0;i<sizeof offsets/sizeof *offsets;++i)
    for(size_t j=0;j<sizeof ttls/sizeof *ttls;++j)
    for(size_t k=0;k<sizeof delays/sizeof *delays;++k){
        room_mqtt_owner o;mock h;setup(&o,&h);room_bus b=make_bus(&h);room_owner_result r;
        room_owner_poll(&o,&b);assert(o.acquisition==1);h.now=offsets[i];assert(room_owner_request(&o,1,1,h.now,ttls[j]));
        room_owner_poll(&o,&b);if(h.now<1000){h.now=1000;room_owner_poll(&o,&b);}
        bool ready=1010<offsets[i]+ttls[j];assert(room_owner_take(&o,1,1,h.now,&r)==ready);
        if(ready){assert(r.id.acquisition==2 && r.id.settings==2);assert(room_owner_current(&o,&r,h.now));
            room_owner_result duplicate;assert(!room_owner_take(&o,1,1,h.now,&duplicate));
            assert(room_owner_claim(&o,&r,h.now));assert(!room_owner_claim(&o,&r,h.now));
            if(mode==0){assert(room_owner_configure(&o,1000,0,h.now));}
            if(mode==1){room_owner_disconnect(&o,1,h.now);assert(room_owner_bind(&o,2,h.now));}
            if(mode==2){assert(room_owner_request(&o,1,2,h.now,100));}
            if(mode==3){h.now=r.deadline;}
            if(mode==4){h.now=2000;h.io=true;room_owner_poll(&o,&b);assert(o.acquisition==3);}
            h.now+=delays[k];assert(!room_owner_current(&o,&r,h.now));assert(!room_owner_claim(&o,&r,h.now));
        }else assert(!r.sample.valid);
        ++cases;
    }
    room_mqtt_owner o;mock h;setup(&o,&h);room_bus b=make_bus(&h);room_owner_result a,c;
    assert(room_owner_request(&o,1,1,0,100));room_owner_poll(&o,&b);assert(room_owner_take(&o,1,1,h.now,&a));
    assert(room_owner_configure(&o,1000,0,h.now));assert(!room_owner_current(&o,&a,h.now));assert(!room_owner_claim(&o,&a,h.now));
    assert(room_owner_request(&o,1,2,h.now,100));room_owner_poll(&o,&b);assert(room_owner_take(&o,1,2,h.now,&c));assert(c.id.settings==a.id.settings+1 && c.id.acquisition==a.id.acquisition+1);
    assert(room_owner_claim(&o,&c,h.now));assert(!room_owner_claim(&o,&c,h.now));
    assert(!room_owner_bind(&o,1,h.now));room_owner_disconnect(&o,0,h.now);assert(o.connected);
    assert(!room_owner_request(&o,1,3,h.now,0));assert(!room_owner_current(&o,&c,h.now));
    assert(!room_owner_request(&o,1,3,h.now,100));assert(!room_owner_request(&o,1,4,UINT64_MAX-1,2));
    assert(!room_owner_request(&o,1,5,0,100) && o.fault);
    setup(&o,&h);o.settings=UINT64_MAX;assert(!room_owner_configure(&o,1000,0,0)&&o.fault);
    setup(&o,&h);o.acquisition=UINT64_MAX;room_owner_poll(&o,&b);assert(o.fault && h.starts==0);
    setup(&o,&h);assert(room_owner_request(&o,1,1,0,100));h.corrupt=true;room_owner_poll(&o,&b);assert(!room_owner_take(&o,1,1,h.now,&a));
    h.corrupt=false;h.now=1000;assert(room_owner_request(&o,1,2,h.now,100));h.rollback=true;room_owner_poll(&o,&b);assert(o.fault && !o.ready);
    printf("MQTT_OWNER_GENERATION_PASS cases=%u\n",cases);return 0;
}
