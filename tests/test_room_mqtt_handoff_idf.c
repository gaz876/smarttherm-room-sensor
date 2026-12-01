#define _POSIX_C_SOURCE 200809L
#include "room_mqtt_handoff_idf.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>
static _Thread_local bool locked;
static int64_t clock_us;
void portENTER_CRITICAL(portMUX_TYPE *m){assert(!locked);assert(!pthread_mutex_lock(m));locked=true;}
void portEXIT_CRITICAL(portMUX_TYPE *m){assert(locked);locked=false;assert(!pthread_mutex_unlock(m));}
int64_t esp_timer_get_time(void){assert(locked);return clock_us;}
static void zero(const uint8_t *p,size_t n){for(size_t i=0;i<n;++i)assert(!p[i]);}
typedef struct {room_handoff_idf *h;room_handoff_id id;uint64_t session;bool ok;unsigned mode;} action;
static void *run(void *arg){
    action *a=arg;
    uint8_t req[40]={1},rep[56]={2};
    if(a->mode==0)a->ok=room_handoff_idf_submit(a->h,a->session,100,req,sizeof req,&a->id);
    if(a->mode==1)a->ok=room_handoff_idf_complete(a->h,a->id,90,rep,sizeof rep);
    if(a->mode==2)room_handoff_idf_close(a->h,a->session);
    return NULL;
}
static void race(action *a,action *b){pthread_t x,y;assert(!pthread_create(&x,NULL,run,a));assert(!pthread_create(&y,NULL,run,b));assert(!pthread_join(x,NULL));assert(!pthread_join(y,NULL));}
int main(void){
    room_handoff_idf h=ROOM_HANDOFF_IDF_INITIALIZER;room_handoff_id id,other;uint64_t end;uint8_t req[40]={3},rep[56]={4},in[40],out[56];
    assert(!room_handoff_idf_open(&h,1));assert(!room_handoff_idf_begin(&h,&id,&end,in));zero(in,sizeof in);assert(room_handoff_idf_init(&h,100));assert(!room_handoff_idf_init(&h,100));
    for(uint64_t s=1;s<=128;++s){
        assert(room_handoff_idf_open(&h,s));action a={.h=&h,.session=s},b=a;race(&a,&b);assert(a.ok!=b.ok);id=a.ok?a.id:b.id;
        assert(room_handoff_idf_begin(&h,&other,&end,in)&&other.serial==id.serial&&end==100&&in[0]==1);
        a=(action){.h=&h,.id=id,.mode=1};b=(action){.h=&h,.session=s,.mode=2};race(&a,&b);
        assert(!room_handoff_idf_take(&h,id,&end,out)&&!end);zero(out,sizeof out);assert(!room_handoff_idf_open(&h,s));
    }
    assert(room_handoff_idf_open(&h,129));assert(room_handoff_idf_submit(&h,129,100,req,sizeof req,&id));assert(room_handoff_idf_begin(&h,&other,&end,in)&&in[0]==3);assert(room_handoff_idf_complete(&h,id,90,rep,sizeof rep));
    clock_us=89999;assert(room_handoff_idf_take(&h,id,&end,out)&&end==90&&out[0]==4);
    assert(room_handoff_idf_submit(&h,129,100,req,sizeof req,&id));room_handoff_idf_cancel(&h,id);assert(!room_handoff_idf_begin(&h,&other,&end,in));
    assert(room_handoff_idf_submit(&h,129,100,req,sizeof req,&id));room_handoff_idf_invalidate(&h);assert(!room_handoff_idf_begin(&h,&other,&end,in));
    clock_us=-1;assert(!room_handoff_idf_open(&h,130));clock_us=90000;assert(!room_handoff_idf_open(&h,131));assert(!room_handoff_idf_init(&h,100));
    assert(!pthread_mutex_destroy(&h.lock));puts("ROOM_HANDOFF_IDF_MOCK_PASS races=256");return 0;
}
