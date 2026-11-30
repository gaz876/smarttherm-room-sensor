#include "room_mqtt_store_binding.h"
#include <string.h>
static bool payload_matches(const room_owner_result *r,const void *p,size_t n){
    if(!r||!p||!n||n>=sizeof r->sample.temperature)return false;
    const char *end=memchr(r->sample.temperature,0,sizeof r->sample.temperature);
    return end&&(size_t)(end-r->sample.temperature)==n&&
        memcmp(r->sample.temperature,p,n)==0;
}
static room_store_stamp stamp(const room_owner_result *r){
    return (room_store_stamp){r->id.association,r->id.ticket,r->id.settings,
        r->id.acquisition,r->deadline};
}
bool room_store_capture(room_mqtt_owner *o,const room_owner_result *r,uint64_t source,
    const void *p,size_t n,uint64_t now,room_store_stamp *out){
    if(!out)return false;
    *out=(room_store_stamp){0};
    if(!o||!r||!source||source!=r->id.association||!payload_matches(r,p,n)||
       !room_owner_claim(o,r,now))return false;
    *out=stamp(r);return true;
}
bool room_store_current(room_mqtt_owner *o,const room_owner_result *r,
    const room_store_stamp *s,uint64_t source,const void *p,size_t n,uint64_t now){
    if(!o||!r||!s||!o->claimed||!source||source!=s->association||
       s->association!=r->id.association||!s->ticket||s->ticket!=r->id.ticket||
       !s->settings||s->settings!=r->id.settings||!s->acquisition||
       s->acquisition!=r->id.acquisition||!s->deadline||s->deadline!=r->deadline||
       now>=s->deadline||!payload_matches(r,p,n))return false;
    return room_owner_current(o,r,now);
}
