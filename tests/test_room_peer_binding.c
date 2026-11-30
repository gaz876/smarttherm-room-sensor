#include "room_peer_binding.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {uint8_t bytes[ROOM_BOOT_RECORD_SIZE];bool fail;} disk;
static bool read_disk(void *ctx,uint8_t *p,size_t *n){
    disk *d=ctx;if(d->fail||*n<sizeof d->bytes)return false;
    memcpy(p,d->bytes,sizeof d->bytes);*n=sizeof d->bytes;return true;
}
static bool commit_disk(void *ctx,const uint8_t *p,size_t n){
    disk *d=ctx;if(d->fail||n!=sizeof d->bytes)return false;
    memcpy(d->bytes,p,n);return true;
}
static uint64_t reserve(disk *d){room_boot_store s={d,read_disk,commit_disk};uint64_t e=0;assert(room_boot_reserve(&s,&e));return e;}
static bool same(room_lease_link a,room_lease_link b){return a.receiver_boot==b.receiver_boot&&a.sensor_boot==b.sensor_boot&&a.association==b.association;}
static void pair(room_peer_receiver *r,room_peer_sensor *s,uint64_t rb,uint64_t sb,uint64_t rg,uint64_t sg,uint64_t now,room_lease_link *link){
    room_lease_link observed;
    assert(room_peer_receiver_connect(r,rb,rg,sb,now,link));
    assert(room_peer_sensor_connect(s,sb,sg,rb,*link));
    assert(room_peer_receiver_link(r,rb,rg,&observed)&&same(*link,observed));
    assert(room_peer_sensor_link(s,sb,sg,&observed)&&same(*link,observed));
}
int main(void){
    unsigned cases=0;
    for(unsigned mode=0;mode<4;mode++)for(uint64_t base=0;base<8;base++)for(uint64_t ttl=1;ttl<=8;ttl++){
        disk rd={0},sd={0};room_boot_record(base,rd.bytes);room_boot_record(base+17,sd.bytes);
        uint64_t rb=reserve(&rd),sb=reserve(&sd),old_rb=rb,old_sb=sb,rg=1,sg=1;
        room_peer_receiver r;room_peer_sensor s;room_lease_link old,link,tmp;room_lease_request q;
        assert(room_peer_receiver_init(&r,rb,20,0)&&room_peer_sensor_init(&s,sb));
        pair(&r,&s,rb,sb,rg,sg,0,&old);
        assert(room_lease_issue(&r.lease,0,ttl,&q));room_lease_sample delayed={q,1};
        assert(room_lease_accept(&r.lease,0,old,delayed));
        assert(room_lease_usable(&r.lease,0,old));
        room_peer_receiver_disconnect(&r,rb,rg,0);room_peer_sensor_disconnect(&s,sb,sg);
        assert(!room_lease_usable(&r.lease,0,old));
        if(mode&1){rb=reserve(&rd);rg=0;assert(room_peer_receiver_init(&r,rb,20,0));}
        if(mode&2){sb=reserve(&sd);sg=0;assert(room_peer_sensor_init(&s,sb));}
        assert(rb==old_rb+(mode&1?1u:0u)&&sb==old_sb+(mode&2?1u:0u));
        pair(&r,&s,rb,sb,++rg,++sg,0,&link);assert(!same(old,link));
        room_peer_receiver_disconnect(&r,old_rb,1,0);room_peer_sensor_disconnect(&s,old_sb,1);
        assert(room_peer_receiver_link(&r,rb,rg,&tmp)&&same(tmp,link));
        assert(room_peer_sensor_link(&s,sb,sg,&tmp)&&same(tmp,link));
        assert(!room_peer_receiver_connect(&r,old_rb,1,old_sb,0,&tmp));
        assert(!room_peer_sensor_connect(&s,old_sb,1,old_rb,old));
        assert(room_lease_issue(&r.lease,0,ttl,&q));
        assert(!room_lease_accept(&r.lease,0,link,delayed));
        assert(!room_lease_usable(&r.lease,0,link));
        assert(room_lease_accept(&r.lease,0,link,(room_lease_sample){q,1}));
        assert(room_lease_usable(&r.lease,ttl-1,link));assert(!room_lease_usable(&r.lease,ttl,link));
        assert(!room_peer_receiver_connect(&r,rb,++rg,sb-1,ttl,&tmp));
        assert(!room_peer_receiver_link(&r,rb,rg,&tmp));assert(!room_lease_usable(&r.lease,ttl,link));
        assert(!room_peer_sensor_connect(&s,sb,++sg,rb,link));assert(!room_peer_sensor_link(&s,sb,sg,&tmp));
        pair(&r,&s,rb,sb,++rg,++sg,ttl,&link);++cases;
    }
    room_peer_receiver r;room_peer_sensor s;room_lease_link l,tmp;
    assert(room_peer_receiver_init(&r,9,20,5)&&room_peer_sensor_init(&s,4));
    pair(&r,&s,9,4,1,1,5,&l);
    assert(!room_peer_receiver_connect(&r,9,2,4,4,&tmp));assert(!room_peer_receiver_link(&r,9,2,&tmp));
    assert(!room_peer_receiver_connect(&r,9,3,4,6,&tmp));
    assert(!room_peer_sensor_connect(&s,4,2,9,(room_lease_link){9,5,2}));
    assert(!room_peer_sensor_link(&s,4,2,&tmp));
    assert(!room_peer_sensor_connect(&s,4,3,8,(room_lease_link){8,4,2}));
    assert(!room_peer_sensor_link(&s,4,3,&tmp));
    assert(room_peer_receiver_init(&r,9,20,0)&&room_peer_sensor_init(&s,4));
    pair(&r,&s,9,4,1,1,0,&l);
    room_peer_receiver_disconnect(&r,9,3,0);room_peer_sensor_disconnect(&s,4,3);
    assert(!room_peer_receiver_link(&r,9,1,&tmp));assert(!room_peer_sensor_link(&s,4,1,&tmp));
    assert(!room_peer_receiver_connect(&r,9,2,4,0,&tmp));assert(!room_peer_sensor_connect(&s,4,2,9,l));
    assert(!room_peer_receiver_connect(&r,9,3,4,0,&tmp));assert(!room_peer_sensor_connect(&s,4,3,9,l));
    pair(&r,&s,9,4,4,4,0,&l);
    printf("ROOM_PEER_BINDING_PASS cases=%u\n",cases);return 0;
}
