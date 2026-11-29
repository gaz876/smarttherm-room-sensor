/* Offline owner-task contract fixture: real measurement and serialization code,
 * synthetic bus and authenticated session label. No firmware or network use. */
#include "room_mqtt_sample.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct { uint64_t now; unsigned starts, reads; bool corrupt, fail, rollback; } mock;
static bool wr(void *ctx, uint8_t cmd) {
    mock *h=ctx; assert(cmd==0x94 || cmd==0xfd);
    if(cmd==0xfd) ++h->starts;
    return !h->fail;
}
static bool rd(void *ctx,uint8_t *f,size_t n) {
    mock *h=ctx; assert(n==6); ++h->reads;
    f[0]=0x60; f[1]=0; f[2]=sht40_crc(f[0],f[1]);
    f[3]=0x80; f[4]=0; f[5]=sht40_crc(f[3],f[4]);
    if(h->corrupt) f[5]^=1;
    if(h->rollback) h->now=0;
    return true;
}
static void wait_ms(void *ctx,uint32_t ms) { ((mock*)ctx)->now+=ms; }
static uint64_t now_ms(void *ctx) { return ((mock*)ctx)->now; }

typedef struct {
    uint64_t session,ticket,received,deadline,last_now,complete;
    bool pending,ready,fault;
    room_mqtt_sample sample;
} fixture;
static void clear(fixture *f) {
    f->pending=f->ready=false; f->sample=(room_mqtt_sample){0};
}
static bool clock_ok(fixture *f,uint64_t now) {
    if(f->fault || now<f->last_now) { clear(f); f->fault=true; return false; }
    f->last_now=now;
    if(now>=f->deadline) clear(f);
    return true;
}
static bool request(fixture *f,uint64_t session,uint64_t ticket,uint64_t now,uint64_t ttl) {
    if(!clock_ok(f,now) || !session || session!=f->session || ticket<=f->ticket) return false;
    clear(f);
    f->ticket=ticket;
    if(!ttl || ttl>UINT64_MAX-now) return false;
    f->received=now; f->deadline=now+ttl; f->pending=true;
    return true;
}
static void service(fixture *f,room_measure *m,const room_bus *bus) {
    uint64_t before=bus->now_ms(bus->ctx);
    if(!clock_ok(f,before) || !f->pending) return;
    bool attempted=room_poll(m,bus);
    uint64_t after=bus->now_ms(bus->ctx);
    if(!clock_ok(f,after) || !f->pending) return;
    if(!attempted) { if(m->status==ROOM_INVALID || m->status==ROOM_IO_ERROR) clear(f); return; }
    f->pending=false;
    if(m->last_start_ms!=before || before<f->received ||
       room_mqtt_sample_prepare(m,after,&f->sample)!=ROOM_OK ||
       !f->sample.smarttherm_compatible || f->sample.measured_ms!=before) { clear(f); return; }
    f->complete=m->last_complete_ms; f->ready=true;
}
static bool take(fixture *f,const room_measure *m,uint64_t session,uint64_t ticket,uint64_t now,room_mqtt_sample *out) {
    *out=(room_mqtt_sample){0};
    if(!clock_ok(f,now) || !f->ready || session!=f->session || ticket!=f->ticket) return false;
    room_mqtt_sample current;
    bool same=room_mqtt_sample_prepare(m,now,&current)==ROOM_OK && current.smarttherm_compatible &&
        m->last_complete_ms==f->complete && current.measured_ms==f->sample.measured_ms &&
        current.valid_until_ms==f->sample.valid_until_ms && !strcmp(current.temperature,f->sample.temperature) &&
        !strcmp(current.humidity,f->sample.humidity);
    if(same) *out=current;
    clear(f); return same;
}
int main(void) {
    unsigned cases=0;
    const uint64_t offsets[]={12,100,500,999,1000};
    const uint64_t ttls[]={1,10,11,100,500,1000,2000};
    const uint64_t delays[]={0,1,99,500,990,1000};
    for(size_t i=0;i<sizeof offsets/sizeof *offsets;++i)
    for(size_t j=0;j<sizeof ttls/sizeof *ttls;++j)
    for(size_t k=0;k<sizeof delays/sizeof *delays;++k) {
        mock h={0}; room_bus bus={&h,wr,rd,wait_ms,now_ms}; room_measure m; room_init(&m);
        assert(room_configure(&m,1000,0)); assert(room_poll(&m,&bus)); assert(h.starts==1);
        fixture f={.session=1}; room_mqtt_sample out;
        h.now=offsets[i]; assert(request(&f,1,1,h.now,ttls[j])); service(&f,&m,&bus);
        if(offsets[i]<1000) { assert(!f.ready && h.starts==1); h.now=1000; service(&f,&m,&bus); }
        bool fresh=1000+10<offsets[i]+ttls[j];
        assert(f.ready==fresh);
        h.now+=delays[k]; bool expected=fresh && h.now<offsets[i]+ttls[j] && h.now<2000;
        assert(take(&f,&m,1,1,h.now,&out)==expected);
        assert(out.valid==expected); if(expected) assert(out.measured_ms==1000);
        assert(!take(&f,&m,1,1,h.now,&out) && !out.valid); ++cases;
    }
    mock h={0}; room_bus bus={&h,wr,rd,wait_ms,now_ms}; room_measure m; room_init(&m);
    fixture f={.session=7}; room_mqtt_sample out;
    assert(request(&f,7,1,0,100)); service(&f,&m,&bus); assert(f.ready);
    assert(!take(&f,&m,6,1,h.now,&out));
    assert(request(&f,7,2,h.now,100)); assert(!take(&f,&m,7,1,h.now,&out));
    clear(&f); f.session=8; f.ticket=0; h.now=10000;
    assert(request(&f,8,1,h.now,100)); service(&f,&m,&bus); assert(f.ready);
    assert(room_configure(&m,1000,1)); assert(!take(&f,&m,8,1,h.now,&out));
    assert(request(&f,8,2,h.now,100)); h.corrupt=true; service(&f,&m,&bus); assert(!f.ready && !f.pending);
    h.corrupt=false; h.now+=1000; assert(request(&f,8,3,h.now,100)); h.fail=true; service(&f,&m,&bus); assert(!f.ready);
    h.fail=false; h.now+=1000; assert(request(&f,8,4,h.now,100)); h.rollback=true; service(&f,&m,&bus);
    assert(f.fault && !f.ready); assert(!request(&f,8,5,99999,100));
    printf("MQTT_ACQUISITION_CONTRACT_PASS cases=%u\n",cases); return 0;
}
