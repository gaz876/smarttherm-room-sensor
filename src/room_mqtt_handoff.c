#include "room_mqtt_handoff.h"
#include <string.h>
static void clear(room_handoff *h){
    h->phase=ROOM_HANDOFF_EMPTY;h->deadline=0;memset(h->bytes,0,sizeof h->bytes);
}
static void latch(room_handoff *h){clear(h);h->fault=true;h->open=false;}
static bool clock_ok(room_handoff *h,uint64_t now){
    if(!h||h->fault||!h->max_ttl)return false;
    if(now<h->last_now){latch(h);return false;}
    h->last_now=now;
    if(h->phase!=ROOM_HANDOFF_EMPTY&&now>=h->deadline)clear(h);
    return true;
}
static bool match(const room_handoff *h,room_handoff_id id){
    return h->open&&h->phase!=ROOM_HANDOFF_EMPTY&&id.session&&id.serial&&id.session==h->session&&id.serial==h->serial;
}
bool room_handoff_init(room_handoff *h,uint64_t max_ttl,uint64_t now){
    if(!h)return false;
    *h=(room_handoff){.max_ttl=max_ttl,.last_now=now,.fault=!max_ttl};return !h->fault;
}
bool room_handoff_open(room_handoff *h,uint64_t session,uint64_t now){
    if(!clock_ok(h,now)||!session||session<=h->session)return false;
    clear(h);h->session=session;h->open=true;return true;
}
void room_handoff_close(room_handoff *h,uint64_t session,uint64_t now){
    if(clock_ok(h,now)&&session&&session>=h->session){clear(h);h->session=session;h->open=false;}
}
void room_handoff_invalidate(room_handoff *h,uint64_t now){if(clock_ok(h,now))clear(h);}
bool room_handoff_submit(room_handoff *h,uint64_t session,uint64_t now,uint64_t deadline,const void *p,size_t n,room_handoff_id *id){
    if(!id)return false;
    *id=(room_handoff_id){0};
    if(!clock_ok(h,now)||!h->open||session!=h->session||h->phase!=ROOM_HANDOFF_EMPTY||
       !p||n!=ROOM_HANDOFF_REQUEST||deadline<=now||deadline-now>h->max_ttl)return false;
    if(h->serial==UINT64_MAX){latch(h);return false;}
    ++h->serial;h->deadline=deadline;memcpy(h->bytes,p,n);h->phase=ROOM_HANDOFF_QUEUED;
    *id=(room_handoff_id){session,h->serial};return true;
}
bool room_handoff_begin(room_handoff *h,uint64_t now,room_handoff_id *id,uint64_t *deadline,uint8_t out[ROOM_HANDOFF_REQUEST]){
    if(id)*id=(room_handoff_id){0};
    if(deadline)*deadline=0;
    if(out)memset(out,0,ROOM_HANDOFF_REQUEST);
    if(!id||!deadline||!out||!clock_ok(h,now)||!h->open||h->phase!=ROOM_HANDOFF_QUEUED)return false;
    *id=(room_handoff_id){h->session,h->serial};*deadline=h->deadline;memcpy(out,h->bytes,ROOM_HANDOFF_REQUEST);
    memset(h->bytes,0,sizeof h->bytes);h->phase=ROOM_HANDOFF_WORKING;return true;
}
bool room_handoff_complete(room_handoff *h,room_handoff_id id,uint64_t now,uint64_t deadline,const void *p,size_t n){
    if(!clock_ok(h,now)||!match(h,id)||h->phase!=ROOM_HANDOFF_WORKING)return false;
    if(!p||n!=ROOM_HANDOFF_REPLY||deadline<=now||deadline>h->deadline){clear(h);return false;}
    memcpy(h->bytes,p,n);h->deadline=deadline;h->phase=ROOM_HANDOFF_READY;return true;
}
bool room_handoff_take(room_handoff *h,room_handoff_id id,uint64_t now,uint64_t *deadline,uint8_t out[ROOM_HANDOFF_REPLY]){
    if(deadline)*deadline=0;
    if(out)memset(out,0,ROOM_HANDOFF_REPLY);
    if(!deadline||!out||!clock_ok(h,now)||!match(h,id)||h->phase!=ROOM_HANDOFF_READY)return false;
    *deadline=h->deadline;memcpy(out,h->bytes,ROOM_HANDOFF_REPLY);clear(h);return true;
}
void room_handoff_cancel(room_handoff *h,room_handoff_id id,uint64_t now){if(clock_ok(h,now)&&match(h,id))clear(h);}
bool room_handoff_generation_current(room_handoff *h,room_handoff_id id,uint64_t now){
    return clock_ok(h,now)&&h->open&&id.session&&id.serial&&id.session==h->session&&id.serial==h->serial;
}
