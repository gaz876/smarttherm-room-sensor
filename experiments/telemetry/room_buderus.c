#include "room_buderus.h"
#include <stdio.h>
#include <string.h>

static const char *const field[ROOM_BOILER_COUNT]={"BoilerT","RetT","Modulation","Flame","CH"};
static bool eq(const char *p,size_t n,const char *s) { return strlen(s)==n && memcmp(p,s,n)==0; }
static bool digit(char c) { return c>='0' && c<='9'; }
static bool parse(const char *p,size_t n,int32_t min,int32_t max,int32_t *out) {
    if (!n || n>10) return false;
    size_t i=p[0]=='-'?1u:0u, start=i;
    int32_t v=0, frac=0, scale=100;
    while (i<n && digit(p[i])) {
        if (v>999) return false;
        v=v*10+(p[i++]-'0');
    }
    if (i==start) return false;
    if (i<n) {
        if (p[i++]!='.' || i==n) return false;
        for (;i<n;i++,scale/=10) {
            if (!digit(p[i]) || !scale) return false;
            frac+=(p[i]-'0')*scale;
        }
    }
    v=(v*1000+frac)*(start?-1:1);
    if (v<min || v>max) return false;
    *out=v;
    return true;
}
bool room_buderus_bind(room_buderus *b,const char *id,uint64_t session,uint64_t now) {
    if (!b || !id || !session || session<=b->session || now<b->last_ms) return false;
    size_t n=0;
    for (;n<33 && id[n];n++) {
        const char c=id[n];
        if (!digit(c) && !(c>='a'&&c<='z') && !(c>='A'&&c<='Z') && c!='_' && c!='-') return false;
    }
    if (!n || n>32) return false;
    *b=(room_buderus){.session=session,.last_ms=now,.bound=true};
    memcpy(b->id,id,n);
    return true;
}
bool room_buderus_clear(room_buderus *b,uint64_t session) {
    if (!b || !b->bound || b->session!=session) return false;
    b->bound=false;
    memset(b->f,0,sizeof b->f);
    return true;
}
bool room_buderus_feed(room_buderus *b,uint64_t session,uint64_t now,
        const char *topic,size_t topic_len,const char *payload,size_t len,bool replay) {
    if (!b || !b->bound || b->session!=session || now<b->last_ms || !topic || !payload ||
        !topic_len || topic_len>95) return false;
    b->last_ms=now;
    char expected[96];
    const int global=snprintf(expected,sizeof expected,"aha/%s/avty_t",b->id);
    if (global>0 && (size_t)global<sizeof expected && eq(topic,topic_len,expected)) {
        if (eq(payload,len,"offline")) {
            memset(b->f,0,sizeof b->f);
            b->shared=true;b->ot_known=false;b->ot_on=false;
            return true;
        }
        if (!replay && eq(payload,len,"online")) {
            b->shared=true;
            for (unsigned i=0;i<ROOM_BOILER_COUNT;i++) b->f[i].available=true;
            return true;
        }
        return false;
    }
    const int ot=snprintf(expected,sizeof expected,"aha/%s/%s_OT/stat_t",b->id,b->id);
    if (ot>0 && (size_t)ot<sizeof expected && eq(topic,topic_len,expected)) {
        if (eq(payload,len,"OFF")) {
            for (unsigned i=0;i<ROOM_BOILER_COUNT;i++) b->f[i].known=false;
            b->ot_known=true;b->ot_on=false;
            return true;
        }
        if (!replay && eq(payload,len,"ON")) { b->ot_known=true;b->ot_on=true;return true; }
        return false;
    }
    for (unsigned i=0;i<ROOM_BOILER_COUNT;i++) {
        room_boiler_field *f=&b->f[i];
        int n=snprintf(expected,sizeof expected,"aha/%s/%s_%s/avty_t",b->id,b->id,field[i]);
        if (n>0 && (size_t)n<sizeof expected && eq(topic,topic_len,expected)) {
            if (b->shared) return false; /* shared availability is authoritative */
            if (eq(payload,len,"offline")) { *f=(room_boiler_field){0}; return true; }
            if (!replay && eq(payload,len,"online")) { f->available=true; return true; }
            return false;
        }
        n=snprintf(expected,sizeof expected,"aha/%s/%s_%s/stat_t",b->id,b->id,field[i]);
        if (n<=0 || (size_t)n>=sizeof expected || !eq(topic,topic_len,expected)) continue;
        if (replay || !f->available || (b->ot_known&&!b->ot_on)) return false;
        int32_t v=0;
        bool valid;
        if (i>=ROOM_FLAME) {
            v=eq(payload,len,"ON");
            valid=v || eq(payload,len,"OFF");
        } else {
            valid=parse(payload,len,i==ROOM_MODULATION?0:-40000,
                        i==ROOM_MODULATION?100000:150000,&v);
        }
        f->known=valid;
        f->value=valid?v:0;
        f->seen_ms=now;
        return valid;
    }
    return false;
}
uint32_t room_buderus_read(const room_buderus *b,uint64_t now,uint64_t age,int32_t out[ROOM_BOILER_COUNT]) {
    if (!out) return 0;
    uint32_t mask=0;
    for (unsigned i=0;i<ROOM_BOILER_COUNT;i++) {
        out[i]=0;
        if (!b || !b->bound || now<b->last_ms || (b->ot_known&&!b->ot_on) || !b->f[i].known || !b->f[i].available ||
            now<b->f[i].seen_ms || now-b->f[i].seen_ms>=age) continue;
        out[i]=b->f[i].value;
        mask|=UINT32_C(1)<<i;
    }
    return mask;
}
