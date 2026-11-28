#include "room_mqtt_budget.h"
#include <assert.h>
#include <stdio.h>
#define T(s) ((room_mqtt_span){s,sizeof(s)-1})
static uint64_t begin(room_mqtt_budget *b,uint64_t id,room_mqtt_op op,uint64_t now,uint64_t until){
    return room_mqtt_begin(b,id,op,T("test/value"),T("test/value"),0,false,op==ROOM_MQTT_SUBSCRIBE?0:3,now,until);
}
int main(void){
    room_mqtt_budget b={0};uint64_t ids[ROOM_MQTT_SLOTS];
    assert(!room_mqtt_admit(NULL,ROOM_MQTT_ROLE_SENSOR,0,10));
    assert(!room_mqtt_admit(&b,ROOM_MQTT_ROLE_NONE,0,10));
    assert(!room_mqtt_admit(&b,ROOM_MQTT_ROLE_SENSOR,10,10));
    for(size_t i=0;i<ROOM_MQTT_SLOTS;++i){ids[i]=room_mqtt_admit(&b,i?ROOM_MQTT_ROLE_RECEIVER:ROOM_MQTT_ROLE_SENSOR,0,100);assert(ids[i]);}
    assert(!room_mqtt_admit(&b,ROOM_MQTT_ROLE_SENSOR,1,100));
    assert(!begin(&b,ids[0],ROOM_MQTT_SUBSCRIBE,1,10));
    assert(!begin(&b,ids[1],ROOM_MQTT_SEND,1,10));
    assert(!room_mqtt_begin(&b,ids[0],ROOM_MQTT_SEND,T("test/value"),T("other/value"),0,false,3,1,10));
    uint64_t a=begin(&b,ids[0],ROOM_MQTT_SEND,1,10);assert(a);
    assert(!begin(&b,ids[0],ROOM_MQTT_SEND,2,10));
    assert(room_mqtt_current(&b,ids[0],a,9));assert(!room_mqtt_current(&b,ids[0],a,10));
    assert(!room_mqtt_finish(&b,ids[1],a));assert(room_mqtt_finish(&b,ids[0],a));
    uint64_t c=begin(&b,ids[0],ROOM_MQTT_SEND,11,200);assert(c&&c!=a);
    assert(!room_mqtt_finish(&b,ids[0],a));assert(room_mqtt_current(&b,ids[0],c,99));
    assert(!room_mqtt_current(&b,ids[0],c,100));
    assert(room_mqtt_drain(&b,ids[0]));assert(room_mqtt_drain(&b,ids[0]));
    assert(!room_mqtt_current(&b,ids[0],c,99));assert(!room_mqtt_closed(&b,ids[0]));
    assert(!room_mqtt_admit(&b,ROOM_MQTT_ROLE_SENSOR,101,200));
    assert(room_mqtt_finish(&b,ids[0],c));assert(room_mqtt_closed(&b,ids[0]));
    uint64_t d=room_mqtt_admit(&b,ROOM_MQTT_ROLE_SENSOR,101,200);assert(d&&d!=ids[0]);
    assert(!room_mqtt_drain(&b,ids[0]));assert(!room_mqtt_finish(&b,ids[0],c));
    assert(!room_mqtt_closed(&b,d));
    uint64_t sub=begin(&b,ids[1],ROOM_MQTT_SUBSCRIBE,10,0);assert(sub);
    assert(room_mqtt_current(&b,ids[1],sub,99));assert(!room_mqtt_current(&b,ids[1],sub,100));
    assert(room_mqtt_finish(&b,ids[1],sub));assert(!begin(&b,ids[1],ROOM_MQTT_DELIVER,100,200));
    for(size_t i=1;i<ROOM_MQTT_SLOTS;++i){assert(room_mqtt_drain(&b,ids[i]));assert(room_mqtt_closed(&b,ids[i]));}
    for(unsigned i=0;i<10000;++i){uint64_t x=room_mqtt_admit(&b,ROOM_MQTT_ROLE_RECEIVER,0,20);assert(x);uint64_t y=begin(&b,x,ROOM_MQTT_DELIVER,0,10);assert(y);assert(room_mqtt_finish(&b,x,y));assert(room_mqtt_drain(&b,x));assert(room_mqtt_closed(&b,x));}
    room_mqtt_budget e={.serial=UINT64_MAX-1};uint64_t z=room_mqtt_admit(&e,ROOM_MQTT_ROLE_SENSOR,0,10);assert(z==UINT64_MAX);
    assert(!begin(&e,z,ROOM_MQTT_SEND,0,10));assert(!room_mqtt_admit(&e,ROOM_MQTT_ROLE_SENSOR,0,10));
    assert(room_mqtt_drain(&e,z));assert(room_mqtt_closed(&e,z));assert(!room_mqtt_admit(&e,ROOM_MQTT_ROLE_SENSOR,0,10));
    printf("MQTT_BUDGET_OFFLINE_PASS slots=%d bytes=%zu cycles=10000\n",ROOM_MQTT_SLOTS,sizeof b);
}
