#include "room_mqtt_owner.h"
#include <string.h>
static void clear(room_mqtt_owner *o) {
    o->pending=o->ready=o->taken=o->claimed=false;
    o->result=(room_owner_result){0};
}
static void latch(room_mqtt_owner *o) {
    clear(o); o->fault=true; o->connected=false;
    o->measure.sample=(sht40_sample){0}; o->measure.status=ROOM_INVALID;
}
static bool clock_ok(room_mqtt_owner *o,uint64_t now) {
    if(!o || o->fault) return false;
    if(now<o->last_now) { latch(o); return false; }
    o->last_now=now;
    if((o->pending || o->ready || o->taken) && now>=o->deadline) clear(o);
    return true;
}
void room_owner_init(room_mqtt_owner *o) {
    if(!o) return;
    *o=(room_mqtt_owner){.settings=1}; room_init(&o->measure);
}
bool room_owner_bind(room_mqtt_owner *o,uint64_t association,uint64_t now) {
    if(!clock_ok(o,now) || !association || association<=o->association) return false;
    clear(o); o->association=association; o->ticket=0; o->connected=true; return true;
}
void room_owner_disconnect(room_mqtt_owner *o,uint64_t association,uint64_t now) {
    if(clock_ok(o,now) && o->connected && association==o->association) {
        clear(o); o->connected=false;
    }
}
bool room_owner_configure(room_mqtt_owner *o,uint32_t interval,double correction,uint64_t now) {
    if(!clock_ok(o,now)) return false;
    if(o->settings==UINT64_MAX) { latch(o); return false; }
    if(!room_configure(&o->measure,interval,correction)) return false;
    ++o->settings; clear(o); return true;
}
bool room_owner_request(room_mqtt_owner *o,uint64_t association,uint64_t ticket,uint64_t now,uint64_t ttl) {
    if(!clock_ok(o,now) || !o->connected || association!=o->association || !ticket || ticket<=o->ticket) return false;
    /* A syntactically valid newer ticket invalidates its predecessor even if TTL is invalid. */
    clear(o); o->ticket=ticket;
    if(!ttl || ttl>UINT64_MAX-now) return false;
    o->received=now; o->deadline=now+ttl; o->baseline_acquisition=o->acquisition;
    o->pending=true; return true;
}
bool room_owner_recover(room_mqtt_owner *o,uint64_t now) {
    if(!clock_ok(o,now)) return false;
    room_measure next;
    room_init(&next);
    if(!room_configure(&next,o->measure.interval_ms,o->measure.correction)) { latch(o); return false; }
    clear(o); o->measure=next; return true;
}
bool room_owner_poll(room_mqtt_owner *o,const room_bus *bus) {
    if(!o || o->fault) return false;
    if(!bus || !bus->now_ms) { latch(o); return false; }
    uint64_t before=bus->now_ms(bus->ctx);
    if(!clock_ok(o,before)) return false;
    if(o->acquisition==UINT64_MAX) { latch(o); return false; }
    bool attempted=room_poll(&o->measure,bus);
    uint64_t after=bus->now_ms(bus->ctx);
    if(!clock_ok(o,after)) return attempted;
    if(!attempted) {
        if(o->measure.status==ROOM_INVALID || o->measure.status==ROOM_IO_ERROR) clear(o);
        return false;
    }
    ++o->acquisition;
    /* Any new attempt supersedes an unsent sample, including failures. */
    if(o->ready || o->taken) clear(o);
    if(!o->pending) return true;
    uint64_t start=o->measure.last_start_ms;
    if(o->acquisition<=o->baseline_acquisition || start<o->received ||
       start<before || start>after ||
       room_mqtt_sample_prepare(&o->measure,after,&o->result.sample)!=ROOM_OK ||
       !o->result.sample.smarttherm_compatible || o->result.sample.measured_ms!=start) {
        clear(o); return true;
    }
    o->result.id=(room_owner_id){o->association,o->ticket,o->settings,o->acquisition};
    o->result.deadline=o->deadline<o->result.sample.valid_until_ms?o->deadline:o->result.sample.valid_until_ms;
    o->pending=false; o->ready=true;
    return true;
}
bool room_owner_current(room_mqtt_owner *o,const room_owner_result *r,uint64_t now) {
    if(!clock_ok(o,now) || !r || !o->connected || (!o->ready && !o->taken) || !r->sample.valid || !r->sample.smarttherm_compatible ||
       !r->id.ticket || r->id.association!=o->association || r->id.ticket!=o->ticket ||
       r->id.settings!=o->settings || r->id.acquisition!=o->acquisition ||
       now>=r->deadline || now>=o->deadline || r->deadline>o->deadline) return false;
    room_mqtt_sample s;
    if(room_mqtt_sample_prepare(&o->measure,now,&s)!=ROOM_OK || !s.smarttherm_compatible) return false;
    return s.measured_ms==r->sample.measured_ms && s.valid_until_ms==r->sample.valid_until_ms &&
        r->deadline<=s.valid_until_ms && !memcmp(s.temperature,r->sample.temperature,sizeof s.temperature) &&
        !memcmp(s.humidity,r->sample.humidity,sizeof s.humidity);
}
bool room_owner_take(room_mqtt_owner *o,uint64_t association,uint64_t ticket,uint64_t now,room_owner_result *out) {
    if(!out) return false;
    *out=(room_owner_result){0};
    if(!clock_ok(o,now) || !o->ready || association!=o->association || ticket!=o->ticket) return false;
    if(room_owner_current(o,&o->result,now)) *out=o->result;
    clear(o); o->taken=out->sample.valid; return o->taken;
}
bool room_owner_claim(room_mqtt_owner *o,const room_owner_result *r,uint64_t now) {
    if(!room_owner_current(o,r,now) || !o->taken || o->claimed) return false;
    o->claimed=true; return true;
}
