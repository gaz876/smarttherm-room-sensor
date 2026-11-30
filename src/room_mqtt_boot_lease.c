#include "room_mqtt_boot_lease.h"
#include <string.h>
void room_boot_record(uint64_t epoch,uint8_t out[ROOM_BOOT_RECORD_SIZE]){
    for(unsigned i=0;i<8;i++){out[i]=(uint8_t)(epoch>>(8*i));out[i+8]=(uint8_t)~out[i];}
}
static bool decode(const uint8_t *p,size_t n,uint64_t *out){
    if(n!=ROOM_BOOT_RECORD_SIZE)return false;
    uint64_t value=0;
    for(unsigned i=0;i<8;i++){if((unsigned)p[i]+(unsigned)p[i+8]!=255u)return false;value|=(uint64_t)p[i]<<(8*i);}
    *out=value;return true;
}
bool room_boot_reserve(const room_boot_store *s,uint64_t *out){
    if(!out)return false;
    *out=0;
    if(!s||!s->read||!s->commit)return false;
    uint8_t old[ROOM_BOOT_RECORD_SIZE]={0},next[ROOM_BOOT_RECORD_SIZE],verify[ROOM_BOOT_RECORD_SIZE]={0};
    size_t n=sizeof old;uint64_t epoch=0;
    if(!s->read(s->ctx,old,&n)||!decode(old,n,&epoch)||epoch==UINT64_MAX)return false;
    room_boot_record(++epoch,next);
    if(!s->commit(s->ctx,next,sizeof next))return false;
    n=sizeof verify;
    if(!s->read(s->ctx,verify,&n)||n!=sizeof verify||memcmp(next,verify,n))return false;
    *out=epoch;return true;
}
static bool same(room_lease_link a,room_lease_link b){
    return a.receiver_boot==b.receiver_boot&&a.sensor_boot==b.sensor_boot&&a.association==b.association;
}
static void invalidate(room_receiver_lease *r){r->active=r->pending=r->valid=false;}
static bool tick(room_receiver_lease *r,uint64_t now){
    if(!r||r->fault||!r->boot)return false;
    if(now<r->last_now){invalidate(r);r->fault=true;return false;}
    r->last_now=now;
    if(now>=r->deadline)r->pending=r->valid=false;
    return true;
}
bool room_lease_init(room_receiver_lease *r,uint64_t boot,uint64_t max_ttl,uint64_t now){
    if(!r)return false;
    *r=(room_receiver_lease){.boot=boot,.max_ttl=max_ttl,.last_now=now,.fault=!boot||!max_ttl};
    return !r->fault;
}
bool room_lease_bind(room_receiver_lease *r,uint64_t sensor_boot,uint64_t now,room_lease_link *out){
    if(!out)return false;
    *out=(room_lease_link){0};
    if(!r)return false;
    invalidate(r);
    if(!tick(r,now)||!sensor_boot||r->association==UINT64_MAX){r->fault=true;return false;}
    r->link=(room_lease_link){r->boot,sensor_boot,++r->association};
    r->ticket=r->last_acquisition=0;r->active=true;*out=r->link;return true;
}
void room_lease_disconnect(room_receiver_lease *r,room_lease_link link,uint64_t now){
    if(tick(r,now)&&same(r->link,link))invalidate(r);
}
bool room_lease_issue(room_receiver_lease *r,uint64_t now,uint64_t ttl,room_lease_request *out){
    if(!out)return false;
    *out=(room_lease_request){0};
    if(!tick(r,now)||!r->active)return false;
    r->valid=r->pending=false;
    if(!ttl||ttl>r->max_ttl||ttl>UINT64_MAX-now||r->ticket==UINT64_MAX){invalidate(r);return false;}
    r->deadline=now+ttl;r->pending=true;*out=(room_lease_request){r->link,++r->ticket};return true;
}
bool room_lease_accept(room_receiver_lease *r,uint64_t now,room_lease_link authenticated,room_lease_sample s){
    if(!tick(r,now)||!r->active||!r->pending||!same(r->link,authenticated)||
       !same(r->link,s.request.link)||s.request.ticket!=r->ticket||s.acquisition<=r->last_acquisition)return false;
    r->last_acquisition=s.acquisition;r->pending=false;r->valid=true;return true;
}
bool room_lease_usable(room_receiver_lease *r,uint64_t now,room_lease_link authenticated){
    return tick(r,now)&&r->active&&r->valid&&same(r->link,authenticated);
}
