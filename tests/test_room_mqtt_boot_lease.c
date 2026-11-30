#include "room_mqtt_boot_lease.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {uint8_t data[ROOM_BOOT_RECORD_SIZE];unsigned reads,mode;bool present;} disk;
static bool read_disk(void *ctx,uint8_t *p,size_t *n){
    disk *d=ctx;++d->reads;
    if(!d->present||d->mode==1||(d->mode==4&&d->reads==2))return false;
    assert(*n>=sizeof d->data);memcpy(p,d->data,sizeof d->data);
    *n=d->mode==5?15:sizeof d->data;return true;
}
static bool commit_disk(void *ctx,const uint8_t *p,size_t n){
    disk *d=ctx;assert(n==sizeof d->data);
    if(d->mode==2)return false;
    if(d->mode!=6)memcpy(d->data,p,n);
    return d->mode!=3; /* ambiguous: persisted, but caller sees failure */
}
static void boot_test(void){
    for(unsigned mode=0;mode<=6;mode++){
        disk d={.mode=mode,.present=true};room_boot_record(41,d.data);
        room_boot_store s={&d,read_disk,commit_disk};uint64_t epoch=99;
        assert(room_boot_reserve(&s,&epoch)==(mode==0));assert(epoch==(mode==0?42:0));
        d.mode=0;d.reads=0;assert(room_boot_reserve(&s,&epoch));
        assert(epoch==((mode==0||mode==3||mode==4)?43:42));
    }
    disk d={0};room_boot_store s={&d,read_disk,commit_disk};uint64_t epoch=9;
    assert(!room_boot_reserve(&s,&epoch)&&!epoch);
    d.present=true;room_boot_record(0,d.data);assert(room_boot_reserve(&s,&epoch)&&epoch==1);
    d.data[9]^=1;assert(!room_boot_reserve(&s,&epoch)&&!epoch);
    room_boot_record(UINT64_MAX,d.data);assert(!room_boot_reserve(&s,&epoch)&&!epoch);
}
int main(void){
    boot_test();unsigned cases=0;
    for(unsigned mode=0;mode<8;mode++)for(uint64_t ttl=1;ttl<=10;ttl++)for(uint64_t delay=0;delay<=15;delay++){
        room_receiver_lease r;room_lease_link a,b;room_lease_request req,next;
        assert(room_lease_init(&r,1,100,10));assert(room_lease_bind(&r,1,10,&a));
        assert(room_lease_issue(&r,10,ttl,&req));room_lease_sample old={req,1};
        assert(!room_lease_usable(&r,10,a));b=a;next=req;
        switch(mode){
            case 0:break;
            case 1:assert(room_lease_init(&r,2,100,10));assert(room_lease_bind(&r,1,10,&b));assert(room_lease_issue(&r,10,ttl,&next));break;
            case 2:assert(room_lease_bind(&r,2,10,&b));assert(room_lease_issue(&r,10,ttl,&next));break;
            case 3:assert(room_lease_bind(&r,1,10,&b));assert(room_lease_issue(&r,10,ttl,&next));break;
            case 4:assert(room_lease_issue(&r,10,ttl,&next));break;
            case 5:room_lease_disconnect(&r,a,10);break;
            case 6:b.sensor_boot++;break;
            case 7:old.acquisition=0;break;
        }
        uint64_t now=10+delay;bool accepted=mode==0&&delay<ttl;
        assert(room_lease_accept(&r,now,b,old)==accepted);
        assert(room_lease_usable(&r,now,b)==accepted);
        assert(!room_lease_accept(&r,now,b,old));
        if(mode>=1&&mode<=4&&delay<ttl){room_lease_sample fresh={next,1};assert(room_lease_accept(&r,now,b,fresh));assert(room_lease_usable(&r,now,b));}
        assert(!room_lease_usable(&r,10+(delay>ttl?delay:ttl),b));++cases;
    }
    room_receiver_lease r;room_lease_link a,b;room_lease_request q;
    assert(!room_lease_init(&r,0,100,0));assert(!room_lease_bind(&r,1,0,&a));
    assert(room_lease_init(&r,1,100,0));assert(room_lease_bind(&r,1,0,&a));assert(room_lease_bind(&r,1,1,&b));
    room_lease_disconnect(&r,a,1);assert(room_lease_issue(&r,1,1,&q));
    assert(room_lease_accept(&r,1,b,(room_lease_sample){q,2}));assert(!room_lease_usable(&r,0,b));assert(!room_lease_bind(&r,1,2,&a));
    assert(room_lease_init(&r,1,100,0));assert(room_lease_bind(&r,1,0,&a));r.association=UINT64_MAX;assert(!room_lease_bind(&r,1,0,&b));
    assert(room_lease_init(&r,1,100,0));assert(room_lease_bind(&r,1,0,&a));r.ticket=UINT64_MAX;assert(!room_lease_issue(&r,0,1,&q));
    assert(room_lease_bind(&r,1,UINT64_MAX-1,&b));assert(!room_lease_issue(&r,UINT64_MAX-1,2,&q));
    printf("MQTT_BOOT_LEASE_PASS cases=%u\n",cases);return 0;
}
