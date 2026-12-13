#include "room_cloud_queue.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

int main(void) {
    room_cloud_queue q;
    room_cloud_record r;
    const sht40_sample valid={.temperature=21.234,.humidity=47.125,.valid=true},
                       bad={.temperature=NAN,.humidity=50,.valid=true};
    room_cloud_init(&q);
    assert(!room_cloud_capture(&q,0,ROOM_OK,&valid));
    assert(room_cloud_enable(&q,true,100));
    assert(room_cloud_capture(&q,100,ROOM_OK,&valid));
    assert(!room_cloud_take(&q,100,false,&r));
    assert(room_cloud_take(&q,100,true,&r));
    assert(r.sequence==1 && r.temperature_mdeg==21234 && r.humidity_mpermille==47125);
    assert(!room_cloud_take(&q,101,true,&r));
    assert(!room_cloud_finish(&q,101,2,ROOM_CLOUD_ACK,0));
    assert(room_cloud_finish(&q,102,1,ROOM_CLOUD_RETRY,17));
    assert(!room_cloud_take(&q,5118,true,&r));
    assert(room_cloud_take(&q,5119,true,&r));
    assert(room_cloud_finish(&q,5140,r.sequence,ROOM_CLOUD_ACK,0));
    assert(!room_cloud_capture(&q,60099,ROOM_OK,&valid));
    assert(room_cloud_capture(&q,60100,ROOM_OK,&bad));
    assert(room_cloud_capture(&q,190100,ROOM_STALE,&valid));
    assert(q.count==2); /* delayed sampling doesn't invent rows */
    assert(!room_cloud_capture(&q,189999,ROOM_OK,&valid)); /* monotonic only */
    assert(room_cloud_take(&q,190100,true,&r) && r.status==ROOM_INVALID && !r.temperature_mdeg);
    assert(room_cloud_finish(&q,190100,r.sequence,ROOM_CLOUD_AUTH_HOLD,0));
    assert(!room_cloud_take(&q,190100,true,&r));
    assert(room_cloud_enable(&q,false,190100));
    assert(q.count==0 && !q.records[0].sequence);
    assert(room_cloud_enable(&q,true,190100));
    for (unsigned i=0;i<ROOM_CLOUD_CAPACITY+1u;i++)
        assert(room_cloud_capture(&q,190100+ROOM_CLOUD_PERIOD_MS*i,ROOM_OK,&valid));
    uint64_t time=190100+ROOM_CLOUD_PERIOD_MS*ROOM_CLOUD_CAPACITY;
    assert(q.count==ROOM_CLOUD_CAPACITY && q.dropped==1);
    assert(room_cloud_take(&q,time,true,&r) && r.sequence==5);
    assert(room_cloud_enable(&q,false,time+1));
    assert(room_cloud_enable(&q,true,time+2));
    assert(room_cloud_capture(&q,time+2,ROOM_OK,&valid));
    assert(!room_cloud_take(&q,time+2,true,&r));
    assert(room_cloud_finish(&q,time+2,5,ROOM_CLOUD_ACK,0));
    assert(q.count==1 && room_cloud_take(&q,time+2,true,&r) && r.sequence>5);
    room_cloud_init(&q);
    assert(room_cloud_enable(&q,true,UINT64_MAX-1));
    assert(room_cloud_capture(&q,UINT64_MAX-1,ROOM_OK,&valid));
    assert(!room_cloud_capture(&q,UINT64_MAX-1,ROOM_OK,&valid));
    puts("ROOM_CLOUD_QUEUE_PASS cadence/invalid/overflow/retry/offline/consent/ack");
}
