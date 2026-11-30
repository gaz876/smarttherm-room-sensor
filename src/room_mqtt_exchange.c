#include "room_mqtt_exchange.h"
#include <string.h>
static bool same(room_lease_link a,room_lease_link b){
    return a.receiver_boot==b.receiver_boot&&a.sensor_boot==b.sensor_boot&&a.association==b.association;
}
static bool valid(room_lease_request q){return q.link.receiver_boot&&q.link.sensor_boot&&q.link.association&&q.ticket;}
static void put(uint8_t *p,uint64_t n,unsigned bytes){for(unsigned i=0;i<bytes;i++)p[i]=(uint8_t)(n>>(8*(bytes-1-i)));}
static uint64_t get(const uint8_t *p,unsigned bytes){uint64_t n=0;for(unsigned i=0;i<bytes;i++)n=(n<<8)|p[i];return n;}
static void pack(uint8_t *p,unsigned type,room_lease_request q){
    memcpy(p,"RML1",4);p[4]=(uint8_t)type;
    put(p+8,q.link.receiver_boot,8);put(p+16,q.link.sensor_boot,8);
    put(p+24,q.link.association,8);put(p+32,q.ticket,8);
}
static bool unpack(const uint8_t *p,size_t n,unsigned type,room_lease_request *q){
    size_t expected=type==1?ROOM_EXCHANGE_REQUEST_SIZE:ROOM_EXCHANGE_REPLY_SIZE;
    if(!p||n!=expected||memcmp(p,"RML1",4)||p[4]!=type||p[5]||p[6]||p[7])return false;
    *q=(room_lease_request){{get(p+8,8),get(p+16,8),get(p+24,8)},get(p+32,8)};
    return valid(*q);
}
/* Parse only the canonical three-decimal representation emitted by sample_prepare. */
static bool milli(const char *p,int32_t *out){
    size_t i=0;bool negative=p[0]=='-';if(negative)++i;
    unsigned whole=0,digits=0;
    while(i<ROOM_MQTT_VALUE_CAP&&p[i]>='0'&&p[i]<='9'){
        if(digits==2||(digits==1&&whole==0))return false;
        whole=whole*10u+(unsigned)(p[i++]-'0');++digits;
    }
    if(!digits||i+4>=ROOM_MQTT_VALUE_CAP||p[i++]!='.')return false;
    unsigned fraction=0;for(unsigned j=0;j<3;j++){
        if(p[i]<'0'||p[i]>'9')return false;
        fraction=fraction*10u+(unsigned)(p[i++]-'0');
    }
    unsigned value=whole*1000u+fraction;
    if(p[i]||value>50000u||(negative&&!value))return false;
    *out=negative?-(int32_t)value:(int32_t)value;return true;
}
bool room_exchange_issue(room_exchange_receiver *r,uint64_t now,uint64_t ttl,uint8_t out[ROOM_EXCHANGE_REQUEST_SIZE]){
    if(!out)return false;
    memset(out,0,ROOM_EXCHANGE_REQUEST_SIZE);room_lease_request q;
    if(!r||!room_lease_issue(&r->lease,now,ttl,&q))return false;
    pack(out,1,q);return true;
}
bool room_exchange_begin(room_mqtt_owner *o,room_lease_link trusted,uint64_t source,uint64_t now,uint64_t ttl,
    const void *payload,size_t n,room_lease_request *out){
    if(!out)return false;
    *out=(room_lease_request){0};room_lease_request q;
    if(!o||!source||!unpack(payload,n,1,&q)||!same(q.link,trusted)||
       !room_owner_request(o,source,q.ticket,now,ttl))return false;
    *out=q;return true;
}
bool room_exchange_reply(room_mqtt_owner *o,room_lease_link trusted,uint64_t source,room_lease_request q,
    const room_owner_result *r,uint64_t now,uint8_t out[ROOM_EXCHANGE_REPLY_SIZE]){
    if(!out)return false;
    memset(out,0,ROOM_EXCHANGE_REPLY_SIZE);int32_t t;
    if(!o||!r||!source||!valid(q)||!same(q.link,trusted)||r->id.association!=source||
       r->id.ticket!=q.ticket||!r->id.acquisition||!room_owner_current(o,r,now)||
       !milli(r->sample.temperature,&t))return false;
    pack(out,2,q);put(out+40,r->id.acquisition,8);put(out+48,(uint32_t)(t+50000),4);return true;
}
bool room_exchange_receive(room_exchange_receiver *r,uint64_t now,room_lease_link trusted,const void *payload,size_t n){
    const uint8_t *p=payload;room_lease_request q;
    if(!r||!unpack(p,n,2,&q)||p[52]||p[53]||p[54]||p[55])return false;
    uint64_t value=get(p+48,4),acquisition=get(p+40,8);
    if(value>100000u||!acquisition||!room_lease_accept(&r->lease,now,trusted,(room_lease_sample){q,acquisition}))return false;
    r->temperature_milli=(int32_t)value-50000;return true;
}
bool room_exchange_temperature(room_exchange_receiver *r,uint64_t now,room_lease_link trusted,int32_t *out){
    if(!out)return false;
    *out=0;
    if(!r||!room_lease_usable(&r->lease,now,trusted))return false;
    *out=r->temperature_milli;return true;
}
