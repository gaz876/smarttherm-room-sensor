#include "room_mqtt_owner.h"
#include <assert.h>
#include <stdio.h>
typedef struct {uint64_t now; unsigned step,resets,starts; bool io,corrupt;} mock;
static bool wr(void *p,uint8_t c){mock *m=p;if(c==0x94)++m->resets;if(c==0xfd)++m->starts;return !m->io;}
static bool rd(void *p,uint8_t *f,size_t n){mock *m=p;assert(n==6);f[0]=0x60;f[1]=0;f[2]=sht40_crc(f[0],f[1]);f[3]=0x80;f[4]=0;f[5]=sht40_crc(f[3],f[4]);if(m->corrupt)f[5]^=1;return !m->io;}
static void delay(void *p,uint32_t ms){((mock*)p)->now+=ms;}
static uint64_t now(void *p){mock *m=p;uint64_t t=m->now;m->now+=m->step;return t;}
int main(void){
    unsigned cases=0;
    for(unsigned step=0;step<4;++step)for(unsigned mode=0;mode<5;++mode)for(unsigned k=0;k<8;++k){
        mock m={.now=100,.step=step};room_bus bus={&m,wr,rd,delay,now};
        room_mqtt_owner o;room_owner_init(&o);room_owner_result old,fresh; sht40_sample snap;
        assert(room_owner_configure(&o,1000,0,m.now));assert(room_owner_bind(&o,1,m.now));
        assert(room_owner_request(&o,1,1,m.now,1000));assert(room_owner_poll(&o,&bus));
        assert(room_owner_take(&o,1,1,m.now,&old));assert(room_owner_current(&o,&old,m.now));
        assert(room_snapshot(&o.measure,m.now,&snap)==ROOM_OK&&snap.valid);
        assert(snap.measured_ms==old.sample.measured_ms&&m.starts==1&&m.resets==1);
        assert(!room_owner_poll(&o,&bus)&&o.acquisition==1);
        m.now+=k;
        if(mode==0){assert(room_owner_recover(&o,m.now));assert(o.measure.reset_needed);}
        if(mode==1){assert(room_owner_configure(&o,2000,1.0,m.now));}
        if(mode==2){m.now=o.measure.last_start_ms+1000;m.io=true;assert(room_owner_poll(&o,&bus));assert(room_owner_recover(&o,m.now));m.io=false;}
        if(mode==3){m.now=o.measure.last_start_ms+1000;m.corrupt=true;assert(room_owner_poll(&o,&bus));assert(room_owner_recover(&o,m.now));m.corrupt=false;}
        if(mode==4){assert(room_owner_request(&o,1,2,m.now,500));assert(room_owner_recover(&o,m.now));}
        assert(!room_owner_current(&o,&old,m.now));assert(!room_owner_claim(&o,&old,m.now));
        assert(room_snapshot(&o.measure,m.now,&snap)==ROOM_NOT_READY&&!snap.valid);
        assert(o.association==1&&o.connected&&o.settings==(mode==1?3u:2u));
        assert(o.measure.interval_ms==(mode==1?2000u:1000u));
        assert(!room_owner_request(&o,1,1,m.now,1000));
        assert(room_owner_request(&o,1,3,m.now,1000));assert(room_owner_poll(&o,&bus));
        assert(room_owner_take(&o,1,3,m.now,&fresh));assert(fresh.id.acquisition>old.id.acquisition);
        assert(room_snapshot(&o.measure,m.now,&snap)==ROOM_OK&&snap.measured_ms==fresh.sample.measured_ms);
        assert(room_owner_claim(&o,&fresh,m.now));assert(!room_owner_claim(&o,&fresh,m.now));
        assert(!room_owner_current(&o,&old,m.now));
        assert(!room_owner_recover(&o,0)&&o.fault);assert(!room_owner_poll(&o,&bus));
        assert(room_snapshot(&o.measure,m.now,&snap)==ROOM_INVALID&&!snap.valid);++cases;
    }
    printf("ROOM_OWNER_RUNTIME_PASS cases=%u\n",cases);return 0;
}
