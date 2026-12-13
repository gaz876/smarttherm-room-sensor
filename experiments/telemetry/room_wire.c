#include "room_wire.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#define JSON_SAFE UINT64_C(9007199254740991)
static const char *literal(char b[16], bool have, int32_t v) {
    if (!have) return "null";
    (void)snprintf(b,16,"%" PRId32,v);
    return b;
}
size_t room_wire(const room_cloud_record *r,const char *id,uint32_t mask,
        const int32_t values[ROOM_BOILER_COUNT],char *out,size_t cap) {
    if (!out || cap<2) return 0;
    out[0]='\0';
    if (!r || !id || !values || r->status<ROOM_NOT_READY || r->status>ROOM_STALE ||
        !r->sequence || r->sequence>JSON_SAFE || r->sampled_ms>JSON_SAFE ||
        mask>=(UINT32_C(1)<<ROOM_BOILER_COUNT)) return 0;
    bool nonzero=false;
    for (unsigned i=0;i<32;i++) {
        const char c=id[i];
        if (!((c>='a'&&c<='f')||(c>='0'&&c<='9'))) return 0;
        nonzero|=c!='0';
    }
    if (!nonzero || id[32]) return 0;
    const bool good=r->status==ROOM_OK;
    if (good && (r->temperature_mdeg< -55000 || r->temperature_mdeg>140000 ||
                 r->humidity_mpermille<0 || r->humidity_mpermille>100000)) return 0;
    static const char *const statuses[]={"not_ready","ok","io_error","invalid","stale"};
    static const int32_t lo[ROOM_BOILER_COUNT]={-40000,-40000,0,0,0};
    static const int32_t hi[ROOM_BOILER_COUNT]={150000,150000,100000,1,1};
    char buf[ROOM_BOILER_COUNT+2][16];
    const char *p[ROOM_BOILER_COUNT];
    for (unsigned i=0;i<ROOM_BOILER_COUNT;i++) {
        bool have=(mask&(UINT32_C(1)<<i))!=0;
        if (have && (values[i]<lo[i] || values[i]>hi[i])) return 0;
        p[i]=literal(buf[i],have,values[i]);
    }
    int n=snprintf(out,cap,"{\"v\":1,\"boot\":\"%s\",\"seq\":%" PRIu64
        ",\"monotonic_ms\":%" PRIu64 ",\"indoor\":{\"status\":\"%s\",\"temperature_mdeg\":%s"
        ",\"humidity_mpermille\":%s},\"boiler\":{\"flow_mdeg\":%s,\"return_mdeg\":%s,"
        "\"modulation_mpermille\":%s,\"flame\":%s,\"ch\":%s}}",id,r->sequence,r->sampled_ms,
        statuses[r->status],literal(buf[ROOM_BOILER_COUNT],good,r->temperature_mdeg),
        literal(buf[ROOM_BOILER_COUNT+1],good,r->humidity_mpermille),
        p[ROOM_FLOW],p[ROOM_RETURN],p[ROOM_MODULATION],p[ROOM_FLAME],p[ROOM_CH]);
    if (n<0 || n>1024 || (size_t)n>=cap) {out[0]='\0';return 0;}
    return (size_t)n;
}
