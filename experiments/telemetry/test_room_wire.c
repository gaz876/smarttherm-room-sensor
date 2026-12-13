#include "room_wire.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    room_cloud_queue q; room_cloud_record rec;
    room_buderus b={0}; int32_t boiler[ROOM_BOILER_COUNT]; char json[1025];
    const char *id="aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    const char *av="aha/Lab/Lab_BoilerT/avty_t", *st="aha/Lab/Lab_BoilerT/stat_t";
    const sht40_sample reading={.temperature=20.012,.humidity=47.100,.measured_ms=10,.valid=true};
    assert(room_buderus_bind(&b,"Lab",1u,10u));
    assert(room_buderus_feed(&b,1,10,av,strlen(av),"online",6,false));
    assert(room_buderus_feed(&b,1,10,st,strlen(st),"42.100",6,false));
    room_cloud_init(&q);
    assert(room_cloud_enable(&q,true,10));
    assert(room_cloud_capture(&q,10,ROOM_OK,&reading));
    assert(room_cloud_take(&q,10,true,&rec));
    uint32_t mask=room_buderus_read(&b,10,60000,boiler);
    assert(mask==(1u<<ROOM_FLOW));
    assert(!room_wire(&rec,"short",mask,boiler,json,sizeof json));
    assert(!room_wire(&rec,id,mask,boiler,json,16) && json[0]==0);
    assert(room_wire(&rec,id,mask,boiler,json,sizeof json));
    puts(json);
}
