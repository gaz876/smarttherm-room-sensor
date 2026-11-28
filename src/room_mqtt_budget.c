#include "room_mqtt_budget.h"
static room_mqtt_slot *find(room_mqtt_budget *b,uint64_t id){
    if(!b||!id)return NULL;
    for(size_t i=0;i<ROOM_MQTT_SLOTS;++i)if(b->slots[i].session==id)return &b->slots[i];
    return NULL;
}
static uint64_t next(room_mqtt_budget *b){
    if(b->serial==UINT64_MAX)return 0;
    return ++b->serial;
}
uint64_t room_mqtt_admit(room_mqtt_budget *b,room_mqtt_role role,uint64_t now,uint64_t until){
    if(!b||(role!=ROOM_MQTT_ROLE_SENSOR&&role!=ROOM_MQTT_ROLE_RECEIVER)||now>=until)return 0;
    for(size_t i=0;i<ROOM_MQTT_SLOTS;++i)if(!b->slots[i].session){
        uint64_t id=next(b);if(!id)return 0;
        b->slots[i]=(room_mqtt_slot){.session=id,.lease_until=until,.role=role};return id;
    }
    return 0;
}
uint64_t room_mqtt_begin(room_mqtt_budget *b,uint64_t id,room_mqtt_op op,
    room_mqtt_span cfg,room_mqtt_span req,unsigned qos,bool retain,size_t len,uint64_t now,uint64_t deadline){
    room_mqtt_slot *s=find(b,id);
    if(!s||s->draining||s->operation||now>=s->lease_until)return 0;
    if(!room_mqtt_policy_allow(s->role,op,cfg,req,qos,retain,len,now,deadline))return 0;
    uint64_t token=next(b);if(!token)return 0;
    s->operation=token;
    s->operation_until=op==ROOM_MQTT_SUBSCRIBE||s->lease_until<deadline?s->lease_until:deadline;
    return token;
}
bool room_mqtt_current(room_mqtt_budget *b,uint64_t id,uint64_t token,uint64_t now){
    room_mqtt_slot *s=find(b,id);
    return s&&token&&s->operation==token&&!s->draining&&now<s->operation_until;
}
bool room_mqtt_finish(room_mqtt_budget *b,uint64_t id,uint64_t token){
    room_mqtt_slot *s=find(b,id);
    if(!s||!token||s->operation!=token)return false;
    s->operation=0;s->operation_until=0;return true;
}
bool room_mqtt_drain(room_mqtt_budget *b,uint64_t id){
    room_mqtt_slot *s=find(b,id);if(!s)return false;s->draining=true;return true;
}
bool room_mqtt_closed(room_mqtt_budget *b,uint64_t id){
    room_mqtt_slot *s=find(b,id);
    if(!s||!s->draining||s->operation)return false;
    *s=(room_mqtt_slot){0};return true;
}
