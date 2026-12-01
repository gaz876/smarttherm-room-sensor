#include "room_mqtt_handoff_idf.h"
#include "esp_timer.h"
#include <string.h>
/* The ESP timer is lock-free and ISR-callable; sample it only inside the
 * short critical section so calls from two tasks cannot reverse timestamps. */
static void revoke(room_handoff_idf *h){h->grant=(room_handoff_grant){0};}
static bool same_id(room_handoff_id a,room_handoff_id b){return a.session&&a.serial&&a.session==b.session&&a.serial==b.serial;}
static bool now_locked(room_handoff_idf *h,uint64_t *now){
    if(!h->initialized||h->model.fault)return false;
    int64_t raw=esp_timer_get_time();
    if(raw<0){room_handoff_invalidate(&h->model,h->model.last_now);h->model.fault=true;h->model.open=false;revoke(h);return false;}
    *now=(uint64_t)raw/1000u;return true;
}
bool room_handoff_idf_init(room_handoff_idf *h,uint64_t max_ttl){
    if(!h)return false;
    portENTER_CRITICAL(&h->lock);
    bool ok=false;
    if(!h->initialized){
        int64_t raw=esp_timer_get_time();h->initialized=true;
        ok=room_handoff_init(&h->model,raw>=0?max_ttl:0,raw>=0?(uint64_t)raw/1000u:0);
    }
    portEXIT_CRITICAL(&h->lock);return ok;
}
static bool link_valid(room_handoff_link l){return l.receiver_boot&&l.sensor_boot&&l.association;}
static bool open_with_link(room_handoff_idf *h,uint64_t session,room_handoff_link link){
    if(!h)return false;
    portENTER_CRITICAL(&h->lock);uint64_t now;
    bool ok=now_locked(h,&now)&&room_handoff_open(&h->model,session,now);
    if(ok){h->link=link;revoke(h);}
    portEXIT_CRITICAL(&h->lock);return ok;
}
bool room_handoff_idf_open(room_handoff_idf *h,uint64_t session){
    return open_with_link(h,session,(room_handoff_link){0});
}
bool room_handoff_idf_open_bound(room_handoff_idf *h,uint64_t session,room_handoff_link link){
    return link_valid(link)&&open_with_link(h,session,link);
}
void room_handoff_idf_close(room_handoff_idf *h,uint64_t session){
    if(!h)return;
    portENTER_CRITICAL(&h->lock);uint64_t now;
    if(now_locked(h,&now))room_handoff_close(&h->model,session,now);
    if(!h->model.open){h->link=(room_handoff_link){0};revoke(h);}
    portEXIT_CRITICAL(&h->lock);
}
void room_handoff_idf_invalidate(room_handoff_idf *h){
    if(!h)return;
    portENTER_CRITICAL(&h->lock);uint64_t now;
    if(now_locked(h,&now))room_handoff_invalidate(&h->model,now);
    revoke(h);
    portEXIT_CRITICAL(&h->lock);
}
void room_handoff_idf_stop(room_handoff_idf *h){
    if(!h)return;
    portENTER_CRITICAL(&h->lock);uint64_t now;
    if(now_locked(h,&now))room_handoff_invalidate(&h->model,now);
    h->initialized=true;h->model.fault=true;h->model.open=false;
    h->link=(room_handoff_link){0};revoke(h);
    portEXIT_CRITICAL(&h->lock);
}
bool room_handoff_idf_submit(room_handoff_idf *h,uint64_t session,uint64_t deadline,const void *p,size_t n,room_handoff_id *id){
    if(id)*id=(room_handoff_id){0};
    if(!h)return false;
    portENTER_CRITICAL(&h->lock);uint64_t now;
    bool ok=now_locked(h,&now)&&room_handoff_submit(&h->model,session,now,deadline,p,n,id);
    if(ok)revoke(h);
    portEXIT_CRITICAL(&h->lock);return ok;
}
bool room_handoff_idf_begin(room_handoff_idf *h,room_handoff_id *id,uint64_t *end,uint8_t out[ROOM_HANDOFF_REQUEST]){
    if(id)*id=(room_handoff_id){0};
    if(end)*end=0;
    if(out)memset(out,0,ROOM_HANDOFF_REQUEST);
    if(!h)return false;
    portENTER_CRITICAL(&h->lock);uint64_t now;
    bool ok=now_locked(h,&now)&&room_handoff_begin(&h->model,now,id,end,out);
    portEXIT_CRITICAL(&h->lock);return ok;
}
bool room_handoff_idf_begin_bound(room_handoff_idf *h,room_handoff_id *id,uint64_t *end,room_handoff_link *link,uint8_t out[ROOM_HANDOFF_REQUEST]){
    if(id)*id=(room_handoff_id){0};
    if(end)*end=0;
    if(link)*link=(room_handoff_link){0};
    if(out)memset(out,0,ROOM_HANDOFF_REQUEST);
    if(!h||!link)return false;
    portENTER_CRITICAL(&h->lock);uint64_t now;
    bool ok=now_locked(h,&now)&&link_valid(h->link)&&room_handoff_begin(&h->model,now,id,end,out);
    if(ok)*link=h->link;
    portEXIT_CRITICAL(&h->lock);return ok;
}
bool room_handoff_idf_complete(room_handoff_idf *h,room_handoff_id id,uint64_t deadline,const void *p,size_t n){
    if(!h)return false;
    portENTER_CRITICAL(&h->lock);uint64_t now;
    bool ok=now_locked(h,&now)&&room_handoff_complete(&h->model,id,now,deadline,p,n);
    portEXIT_CRITICAL(&h->lock);return ok;
}
bool room_handoff_idf_take(room_handoff_idf *h,room_handoff_id id,uint64_t *end,uint8_t out[ROOM_HANDOFF_REPLY]){
    if(end)*end=0;
    if(out)memset(out,0,ROOM_HANDOFF_REPLY);
    if(!h)return false;
    portENTER_CRITICAL(&h->lock);uint64_t now;
    bool ok=now_locked(h,&now)&&room_handoff_take(&h->model,id,now,end,out);
    if(ok&&link_valid(h->link)){
        h->grant=(room_handoff_grant){.id=id,.deadline=*end};
        memcpy(h->grant.bytes,out,ROOM_HANDOFF_REPLY);
    }
    portEXIT_CRITICAL(&h->lock);return ok;
}
void room_handoff_idf_cancel(room_handoff_idf *h,room_handoff_id id){
    if(!h)return;
    portENTER_CRITICAL(&h->lock);uint64_t now;
    if(now_locked(h,&now))room_handoff_cancel(&h->model,id,now);
    if(same_id(h->grant.id,id))revoke(h);
    portEXIT_CRITICAL(&h->lock);
}
static bool grant_current(room_handoff_idf *h,room_handoff_id id,const void *p,size_t n){
    uint64_t now;
    if(!now_locked(h,&now)||!link_valid(h->link)||
       !room_handoff_generation_current(&h->model,h->grant.id,now)||now>=h->grant.deadline){
        revoke(h);return false;
    }
    return same_id(h->grant.id,id)&&p&&n==ROOM_HANDOFF_REPLY&&!memcmp(p,h->grant.bytes,n);
}
bool room_handoff_idf_claim(room_handoff_idf *h,room_handoff_id id,const void *p,size_t n,uint64_t *end){
    if(end)*end=0;
    if(!h||!end)return false;
    portENTER_CRITICAL(&h->lock);
    bool ok=grant_current(h,id,p,n)&&!h->grant.claimed;
    if(ok){h->grant.claimed=true;*end=h->grant.deadline;}
    portEXIT_CRITICAL(&h->lock);return ok;
}
bool room_handoff_idf_current(room_handoff_idf *h,room_handoff_id id,const void *p,size_t n){
    if(!h)return false;
    portENTER_CRITICAL(&h->lock);
    bool ok=grant_current(h,id,p,n)&&h->grant.claimed;
    portEXIT_CRITICAL(&h->lock);return ok;
}
