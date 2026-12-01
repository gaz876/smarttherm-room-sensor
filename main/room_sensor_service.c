#include "room_sensor_service.h"
_Static_assert((int)ROOM_HANDOFF_REQUEST==(int)ROOM_EXCHANGE_REQUEST_SIZE,"request size");
_Static_assert((int)ROOM_HANDOFF_REPLY==(int)ROOM_EXCHANGE_REPLY_SIZE,"reply size");
static void cancel(room_sensor_service *s,room_handoff_idf *h){
    if(s->active)room_handoff_idf_cancel(h,s->id);
    *s=(room_sensor_service){0};
}
void room_sensor_service_invalidate(room_sensor_service *s,room_handoff_idf *h){
    if(h)room_handoff_idf_invalidate(h);
    if(s)*s=(room_sensor_service){0};
}
void room_sensor_service_begin(room_sensor_service *s,room_mqtt_owner *o,room_handoff_idf *h,uint64_t now){
    if(!s||!o||!h)return;
    if(o->fault){room_handoff_idf_stop(h);*s=(room_sensor_service){0};return;}
    if(s->active&&now>=s->deadline)cancel(s,h);
    room_handoff_id id;room_handoff_link link;uint64_t deadline;uint8_t wire[ROOM_HANDOFF_REQUEST];
    if(!room_handoff_idf_begin_bound(h,&id,&deadline,&link,wire))return;
    /* A different mailbox id means the previous request was revoked, even
     * if the previous measurement is still physically in progress. */
    cancel(s,h);
    if(deadline<=now||((!o->connected||o->association!=id.session) &&
       !room_owner_bind(o,id.session,now))){
        room_handoff_idf_cancel(h,id);return;
    }
    room_lease_request request;
    if(!room_exchange_begin(o,(room_lease_link){link.receiver_boot,link.sensor_boot,link.association},id.session,now,deadline-now,wire,sizeof wire,&request)){
        room_handoff_idf_cancel(h,id);return;
    }
    *s=(room_sensor_service){.id=id,.request=request,.deadline=deadline,.active=true};
}
void room_sensor_service_finish(room_sensor_service *s,room_mqtt_owner *o,room_handoff_idf *h,uint64_t now){
    if(!s||!o||!h)return;
    if(o->fault){room_handoff_idf_stop(h);*s=(room_sensor_service){0};return;}
    if(o->measure.status==ROOM_INVALID||o->measure.status==ROOM_IO_ERROR){
        room_sensor_service_invalidate(s,h);return;
    }
    if(!s->active)return;
    if(now>=s->deadline||!o->connected||o->association!=s->id.session||
       o->ticket!=s->request.ticket||(!o->pending&&!o->ready)){
        cancel(s,h);return;
    }
    if(!o->ready)return;
    room_owner_result result;uint8_t wire[ROOM_HANDOFF_REPLY];
    if(!room_owner_take(o,s->id.session,s->request.ticket,now,&result)||
       !room_exchange_reply(o,s->request.link,s->id.session,s->request,&result,now,wire)){
        cancel(s,h);return;
    }
    /* The mailbox validates identity and deadline again under its lock.
     * This is a copied reply, NOT a broker store or transmission grant. */
    if(!room_handoff_idf_complete(h,s->id,result.deadline,wire,sizeof wire)){
        cancel(s,h);return;
    }
    *s=(room_sensor_service){0};
}
