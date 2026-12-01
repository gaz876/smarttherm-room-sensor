#include "room_mqtt_handoff.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void zero(const uint8_t *p,size_t n){for(size_t i=0;i<n;++i)assert(!p[i]);}
static void setup(room_handoff *h){assert(room_handoff_init(h,100,0));assert(room_handoff_open(h,1,0));}
int main(void){
    unsigned cases=0;
    for(unsigned stage=0;stage<3;++stage)for(unsigned mode=0;mode<6;++mode)for(uint64_t d=0;d<32;++d){
        room_handoff h;setup(&h);uint8_t req[40],reply[56],in[40],out[56];memset(req,7,sizeof req);memset(reply,9,sizeof reply);
        room_handoff_id id,other;uint64_t end;
        assert(room_handoff_submit(&h,1,0,100,req,sizeof req,&id));assert(id.serial==1);uint64_t t=d;
        memset(req,3,sizeof req);assert(!room_handoff_submit(&h,1,0,100,req,sizeof req,&other)&&!other.serial);
        if(stage>=1){assert(room_handoff_begin(&h,0,&other,&end,in)&&end==100&&other.serial==id.serial);for(size_t i=0;i<sizeof in;++i)assert(in[i]==7);assert(!room_handoff_begin(&h,0,&other,&end,in));zero(in,sizeof in);}
        if(stage==2){assert(room_handoff_complete(&h,id,0,90,reply,sizeof reply));assert(!room_handoff_complete(&h,id,0,90,reply,sizeof reply));}
        if(mode==0)room_handoff_cancel(&h,id,d);
        if(mode==1)room_handoff_close(&h,1,d);
        if(mode==2)assert(room_handoff_open(&h,2,d));
        if(mode==3)room_handoff_invalidate(&h,d);
        if(mode==4){t=100;room_handoff_invalidate(&h,t);}
        if(mode==5){assert(!room_handoff_open(&h,1,d));room_handoff_close(&h,0,d);if(stage==0)assert(room_handoff_begin(&h,d,&other,&end,in));if(stage<2)assert(room_handoff_complete(&h,id,d,90,reply,sizeof reply));memset(reply,4,sizeof reply);assert(room_handoff_take(&h,id,d,&end,out)&&end==90);for(size_t i=0;i<sizeof out;++i)assert(out[i]==9);}
        memset(reply,9,sizeof reply);assert(!room_handoff_complete(&h,id,t,100,reply,sizeof reply));assert(!room_handoff_take(&h,id,t,&end,out)&&!end);zero(out,sizeof out);
        if(!h.open)assert(room_handoff_open(&h,2,t));
        assert(room_handoff_submit(&h,h.session,t,t+100,req,sizeof req,&other)&&other.serial==2);
        room_handoff_cancel(&h,id,t);assert(room_handoff_begin(&h,t,&other,&end,in)&&other.serial==2);assert(!room_handoff_complete(&h,id,t,t+100,reply,sizeof reply));assert(room_handoff_complete(&h,other,t,t+1,reply,sizeof reply));assert(!room_handoff_take(&h,other,t+1,&end,out));zero(out,sizeof out);++cases;
    }
    room_handoff h;setup(&h);room_handoff_id id,other;uint64_t end;uint8_t req[40]={0},reply[56]={0},in[40],out[56];
    assert(!room_handoff_submit(&h,1,0,0,req,sizeof req,&id));assert(!room_handoff_submit(&h,1,0,101,req,sizeof req,&id));assert(!room_handoff_submit(&h,1,0,1,req,39,&id));
    assert(room_handoff_submit(&h,1,1,100,req,sizeof req,&id));assert(!room_handoff_begin(&h,0,&other,&end,in)&&h.fault);assert(!room_handoff_open(&h,2,2));
    setup(&h);h.serial=UINT64_MAX;assert(!room_handoff_submit(&h,1,0,100,req,sizeof req,&id)&&h.fault);
    setup(&h);assert(room_handoff_submit(&h,1,0,100,req,sizeof req,&id));assert(room_handoff_begin(&h,0,&other,&end,in));assert(!room_handoff_complete(&h,id,0,101,reply,sizeof reply));assert(!room_handoff_take(&h,id,0,&end,out));zero(out,sizeof out);
    setup(&h);assert(room_handoff_submit(&h,1,0,100,req,sizeof req,&id));assert(room_handoff_begin(&h,0,&other,&end,in));assert(!room_handoff_complete(&h,id,0,100,reply,55));assert(!room_handoff_take(&h,id,0,&end,out));zero(out,sizeof out);
    setup(&h);room_handoff_close(&h,2,1);assert(!room_handoff_open(&h,2,2));assert(room_handoff_open(&h,3,2));room_handoff_close(&h,2,3);assert(h.open&&h.session==3);
    assert(!room_handoff_init(&h,0,0));assert(!room_handoff_open(&h,1,0));
    assert(room_handoff_init(&h,100,UINT64_MAX-2));assert(room_handoff_open(&h,1,UINT64_MAX-2));assert(room_handoff_submit(&h,1,UINT64_MAX-2,UINT64_MAX,req,sizeof req,&id));assert(!room_handoff_begin(&h,UINT64_MAX,&other,&end,in));zero(in,sizeof in);
    printf("ROOM_HANDOFF_PASS cases=%u\n",cases);return 0;
}
