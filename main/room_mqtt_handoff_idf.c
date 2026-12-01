#include "room_mqtt_handoff_idf.h"
#include "esp_timer.h"
#include <string.h>
/* The ESP timer is lock-free and ISR-callable; sample it only inside the
 * short critical section so calls from two tasks cannot reverse timestamps. */
static bool now_locked(room_handoff_idf *h,uint64_t *now){
    if(!h->initialized||h->model.fault)return false;
    int64_t raw=esp_timer_get_time();
    if(raw<0){room_handoff_invalidate(&h->model,h->model.last_now);h->model.fault=true;h->model.open=false;return false;}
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
bool room_handoff_idf_open(room_handoff_idf *h,uint64_t session){
    if(!h)return false;
    portENTER_CRITICAL(&h->lock);uint64_t now;
    bool ok=now_locked(h,&now)&&room_handoff_open(&h->model,session,now);
    portEXIT_CRITICAL(&h->lock);return ok;
}
void room_handoff_idf_close(room_handoff_idf *h,uint64_t session){
    if(!h)return;
    portENTER_CRITICAL(&h->lock);uint64_t now;
    if(now_locked(h,&now))room_handoff_close(&h->model,session,now);
    portEXIT_CRITICAL(&h->lock);
}
void room_handoff_idf_invalidate(room_handoff_idf *h){
    if(!h)return;
    portENTER_CRITICAL(&h->lock);uint64_t now;
    if(now_locked(h,&now))room_handoff_invalidate(&h->model,now);
    portEXIT_CRITICAL(&h->lock);
}
bool room_handoff_idf_submit(room_handoff_idf *h,uint64_t session,uint64_t deadline,const void *p,size_t n,room_handoff_id *id){
    if(id)*id=(room_handoff_id){0};
    if(!h)return false;
    portENTER_CRITICAL(&h->lock);uint64_t now;
    bool ok=now_locked(h,&now)&&room_handoff_submit(&h->model,session,now,deadline,p,n,id);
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
    portEXIT_CRITICAL(&h->lock);return ok;
}
void room_handoff_idf_cancel(room_handoff_idf *h,room_handoff_id id){
    if(!h)return;
    portENTER_CRITICAL(&h->lock);uint64_t now;
    if(now_locked(h,&now))room_handoff_cancel(&h->model,id,now);
    portEXIT_CRITICAL(&h->lock);
}
