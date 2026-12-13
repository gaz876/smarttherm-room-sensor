#include "smart_mqtt.h"
#include <string.h>

typedef struct { const uint8_t *p; size_t n; } span;
typedef struct { const uint8_t *p; size_t n; } cursor;

static bool digit(unsigned char c) { return c>='0' && c<='9'; }
static bool idchar(unsigned char c) {
    return digit(c) || (c>='a'&&c<='z') || (c>='A'&&c<='Z') || c=='_' || c=='-';
}
static bool bounded_cstr(const char *s, size_t max, size_t *len) {
    if (!s || !*s) return false;
    size_t n=1;
    while (n<=max && s[n]) ++n;
    if (n>max) return false;
    *len=n;
    return true;
}
static bool utf8(span s) {
    for (size_t j=0;j<s.n;) {
        uint32_t first=s.p[j++], cp=first, min=0;
        size_t left=0;
        if (first<0x80) {
            if (!first) return false;
        } else if (first>=0xc2 && first<=0xdf) {
            cp=first&0x1f;left=1;min=0x80;
        } else if (first>=0xe0 && first<=0xef) {
            cp=first&0x0f;left=2;min=0x800;
        } else if (first>=0xf0 && first<=0xf4) {
            cp=first&0x07;left=3;min=0x10000;
        } else return false;
        if (s.n-j<left) return false;
        while (left--) {
            const uint8_t c=s.p[j++];
            if ((c&0xc0)!=0x80) return false;
            cp=(cp<<6)|(c&0x3f);
        }
        if (cp<min || cp>0x10ffff || (cp>=0xd800 && cp<=0xdfff) ||
            cp<0x20 || (cp>=0x7f && cp<=0x9f) || (cp>=0xfdd0 && cp<=0xfdef) ||
            (cp&0xffff)>=0xfffe) return false;
    }
    return true;
}
bool smart_mqtt_config_valid(const smart_mqtt_cfg *cfg) {
    size_t id=0,user=0,pass=0;
    if (!cfg || !bounded_cstr(cfg->id,SMART_MQTT_ID_CAP,&id) ||
        !bounded_cstr(cfg->username,SMART_MQTT_USERNAME_CAP,&user) ||
        !bounded_cstr(cfg->password,SMART_MQTT_PASSWORD_CAP,&pass)) return false;
    for (size_t i=0;i<id;++i) if (!idchar((unsigned char)cfg->id[i])) return false;
    return utf8((span){(const uint8_t *)cfg->username,user});
}
smart_mqtt_framing smart_mqtt_frame_size(const uint8_t *bytes, size_t n,
                                        size_t *total) {
    if (!total) return SMART_MQTT_FRAME_INVALID;
    *total=0;
    if (n==0) return SMART_MQTT_FRAME_INCOMPLETE;
    if (!bytes || !(bytes[0]&0xf0) || (bytes[0]&0xf0)==0xf0)
        return SMART_MQTT_FRAME_INVALID;
    if (n==1) return SMART_MQTT_FRAME_INCOMPLETE;
    size_t remaining=bytes[1]&0x7f;
    size_t header=2;
    if (bytes[1]&0x80) {
        if (n==2) return SMART_MQTT_FRAME_INCOMPLETE;
        const uint8_t hi=bytes[2];
        if (!hi || (hi&0x80)) return SMART_MQTT_FRAME_INVALID;
        remaining+=(size_t)hi*128;
        header++;
    }
    if (remaining>SMART_MQTT_PACKET_CAP-header) return SMART_MQTT_FRAME_INVALID;
    *total=header+remaining;
    return n>=*total?SMART_MQTT_FRAME_COMPLETE:SMART_MQTT_FRAME_INCOMPLETE;
}
static bool read8(cursor *c,uint8_t *v) {
    if (!c->n) return false;
    *v=*c->p++;--c->n;return true;
}
static bool read16(cursor *c,uint16_t *v) {
    if (c->n<2) return false;
    *v=(uint16_t)(((uint16_t)c->p[0]<<8)|c->p[1]);
    c->p+=2;c->n-=2;return true;
}
static bool field(cursor *c,span *s) {
    uint16_t n;
    if (!read16(c,&n) || c->n<n) return false;
    *s=(span){c->p,n};c->p+=n;c->n-=n;return true;
}
static bool is(span s,const char *expected) {
    return s.n==strlen(expected) && !memcmp(s.p,expected,s.n);
}
static bool secret_is(span s,const char *expected) {
    size_t n=strlen(expected);
    if (s.n!=n) return false;
    unsigned different=0;
    for (size_t i=0;i<n;++i) different|=s.p[i]^(unsigned char)expected[i];
    return different==0;
}
static size_t append(char *dst,size_t pos,const char *src) {
    const size_t n=strlen(src);
    memcpy(dst+pos,src,n);return pos+n;
}
/* Worst case: "aha/" + 2 IDs of 32 + "/_" + field suffix <= 96. */
static size_t topic(char *buf,const char *id,const char *suffix) {
    size_t n=append(buf,0,"aha/");
    n=append(buf,n,id);
    n=append(buf,n,"/");
    if (suffix) {
        n=append(buf,n,id);n=append(buf,n,"_");n=append(buf,n,suffix);
    } else n=append(buf,n,"avty_t");
    return n;
}
static bool topic_is(span s, const char *id, const char *suffix) {
    char buf[96];
    const size_t n=topic(buf,id,suffix);
    return s.n==n && !memcmp(s.p,buf,n);
}
static bool filter_valid(span s) {
    if (!s.n || !utf8(s)) return false;
    for (size_t i=0;i<s.n;++i) {
        const uint8_t c=s.p[i];
        if (c!='#' && c!='+') continue;
        if (i && s.p[i-1]!='/') return false;
        if (c=='#' && i+1!=s.n) return false;
        if (c=='+' && i+1!=s.n && s.p[i+1]!='/') return false;
    }
    return true;
}
static bool topic_valid(span s) {
    return s.n && utf8(s) && !memchr(s.p,'#',s.n) && !memchr(s.p,'+',s.n);
}
static bool discovery_topic(span name,const char *id) {
    static const char *const components[]={
        "binary_sensor","climate","number","sensor","switch","text",
    };
    static const char prefix[]="homeassistant/",suffix[]="/config";
    const size_t id_n=strlen(id), tail=sizeof suffix-1;
    if (!topic_valid(name) || name.n<sizeof prefix-1 ||
        memcmp(name.p,prefix,sizeof prefix-1)) return false;
    name.p+=sizeof prefix-1;name.n-=sizeof prefix-1;
    const uint8_t *slash=memchr(name.p,'/',name.n);
    if (!slash) return false;
    span entity={name.p,(size_t)(slash-name.p)};
    bool known=false;
    for (size_t i=0;i<sizeof components/sizeof components[0];++i)
        if (is(entity,components[i])) {known=true;break;}
    if (!known) return false;
    name.n-=entity.n+1;name.p=slash+1;
    if (name.n<2*id_n+2+1+tail ||
        memcmp(name.p,id,id_n) || name.p[id_n]!='/' ||
        memcmp(name.p+id_n+1,id,id_n) || name.p[2*id_n+1]!='_' ||
        memcmp(name.p+name.n-tail,suffix,tail)) return false;
    for (size_t i=2*id_n+2;i<name.n-tail;++i)
        if (!idchar(name.p[i])) return false;
    return true;
}
smart_mqtt_framing smart_mqtt_discard_prefix(const smart_mqtt *state,
    const smart_mqtt_cfg *cfg,const uint8_t *bytes,size_t n,size_t *total) {
    if (!total) return SMART_MQTT_FRAME_INVALID;
    *total=0;
    /* 2049..8192 always use exactly two Remaining Length bytes. */
    if (!state || !state->connected || !smart_mqtt_config_valid(cfg) ||
        !bytes || n<3 || bytes[0]!=0x31 || !(bytes[1]&0x80) ||
        !bytes[2] || (bytes[2]&0x80)) return SMART_MQTT_FRAME_INVALID;
    const size_t whole=3u+(bytes[1]&127u)+128u*bytes[2];
    if (whole<=SMART_MQTT_PACKET_CAP || whole>SMART_MQTT_DISCOVERY_CAP)
        return SMART_MQTT_FRAME_INVALID;
    if (n<5) return SMART_MQTT_FRAME_INCOMPLETE;
    const size_t len=256u*bytes[3]+bytes[4];
    if (!len || len>112 || len>=whole-5u) return SMART_MQTT_FRAME_INVALID;
    if (n<5u+len) return SMART_MQTT_FRAME_INCOMPLETE;
    if (!discovery_topic((span){bytes+5,len},cfg->id)) return SMART_MQTT_FRAME_INVALID;
    *total=whole;
    return SMART_MQTT_FRAME_COMPLETE;
}
static size_t varint(uint8_t *p,size_t n) {
    size_t i=0;
    do {
        uint8_t b=(uint8_t)(n&127);n>>=7;
        p[i++]=(uint8_t)(b|(n?128:0));
    } while (n);
    return i;
}
static bool telemetry_topic(span s,const char *id) {
    if (topic_is(s,id,NULL)) return true;
    static const char *const known[]={
        "BoilerT/stat_t","BoilerT/avty_t","RetT/stat_t","RetT/avty_t",
        "Modulation/stat_t","Modulation/avty_t","Flame/stat_t","Flame/avty_t",
        "CH/stat_t","CH/avty_t","OT/stat_t",
    };
    for (size_t i=0;i<sizeof(known)/sizeof(known[0]);++i)
        if (topic_is(s,id,known[i])) return true;
    return false;
}
static smart_mqtt_result refuse(uint8_t *reply,size_t *n,uint8_t reason) {
    reply[0]=0x20;reply[1]=0x02;reply[2]=0;reply[3]=reason;*n=4;
    return SMART_MQTT_REFUSE;
}
smart_mqtt_result smart_mqtt_rx(smart_mqtt *state, const smart_mqtt_cfg *cfg,
    const uint8_t *bytes, size_t n, uint8_t reply[SMART_MQTT_REPLY_CAP],
    size_t *reply_len, smart_mqtt_telemetry telemetry, void *ctx) {
    size_t total;
    if (reply_len) *reply_len=0;
    if (!state) return SMART_MQTT_CLOSE;
    if (!reply || !reply_len || !smart_mqtt_config_valid(cfg) ||
        smart_mqtt_frame_size(bytes,n,&total)!=SMART_MQTT_FRAME_COMPLETE ||
        total!=n) goto close;
    size_t header=(bytes[1]&0x80)?3u:2u;
    cursor c={bytes+header,n-header};
    if (!state->connected) {
        span proto,id,will_topic,will_body,user,pass;
        uint8_t version,flags;
        uint16_t keepalive;
        *state=(smart_mqtt){0};
        if (bytes[0]!=0x10 || !field(&c,&proto) || !is(proto,"MQTT") ||
            !read8(&c,&version)) goto close;
        if (version!=4) return refuse(reply,reply_len,1);
        if (!read8(&c,&flags) || flags!=0xe6 || !read16(&c,&keepalive) ||
            !field(&c,&id) || !field(&c,&will_topic) || !field(&c,&will_body) ||
            !field(&c,&user) || !field(&c,&pass) || c.n || !utf8(id) || !utf8(user))
            goto close;
        if (!is(id,cfg->id)) return refuse(reply,reply_len,2);
        if (!secret_is(user,cfg->username) || !secret_is(pass,cfg->password))
            return refuse(reply,reply_len,4);
        if (!topic_is(will_topic,cfg->id,NULL) || !is(will_body,"offline"))
            return refuse(reply,reply_len,5);
        reply[0]=0x20;reply[1]=0x02;reply[2]=reply[3]=0;*reply_len=4;
        state->connected=true;state->keepalive_seconds=keepalive;
        return SMART_MQTT_OK;
    }
    if (bytes[0]==0x82) {
        uint16_t pid;
        size_t count=0;
        bool granted=false;
        if (!read16(&c,&pid) || !pid) goto close;
        while (c.n) {
            span name;uint8_t qos;
            if (!field(&c,&name) || !read8(&c,&qos) || qos>2 ||
                !filter_valid(name) || count>=SMART_MQTT_REPLY_CAP-5u) goto close;
            const bool match=topic_is(name,cfg->id,"Tindoor/cmd_t");
            reply[5+count++]=match?0:0x80;
            granted|=match;
        }
        if (!count) goto close;
        reply[0]=0x90;
        const size_t i=1+varint(reply+1,2+count);
        reply[i]=(uint8_t)(pid>>8);reply[i+1]=(uint8_t)pid;
        memmove(reply+i+2,reply+5,count);
        *reply_len=i+2+count;
        if (granted) state->subscribed=true;
        return SMART_MQTT_OK;
    }
    if (bytes[0]==0x30 || bytes[0]==0x31) {
        span name;
        if (!field(&c,&name) || !topic_valid(name)) goto close;
        if (c.n<=SMART_MQTT_TELEMETRY_CAP && telemetry && telemetry_topic(name,cfg->id))
            telemetry(ctx,(const char *)name.p,name.n,(const char *)c.p,c.n,
                      (bytes[0]&1)!=0);
        return SMART_MQTT_OK;
    }
    if (bytes[0]==0xc0 && !c.n) {
        reply[0]=0xd0;reply[1]=0;*reply_len=2;return SMART_MQTT_OK;
    }
    if (bytes[0]==0xe0 && !c.n) {
        *state=(smart_mqtt){0};return SMART_MQTT_DISCONNECT;
    }
close:
    *state=(smart_mqtt){0};return SMART_MQTT_CLOSE;
}
static bool decimal(const char *s,size_t n) {
    if (!s || !n || n>12) return false;
    size_t i=s[0]=='-'?1u:0u;
    if (i==n || !digit((unsigned char)s[i])) return false;
    do ++i; while (i<n && digit((unsigned char)s[i]));
    if (i==n) return true;
    if (s[i++]!='.' || i==n) return false;
    do {
        if (!digit((unsigned char)s[i++])) return false;
    } while (i<n);
    return true;
}
size_t smart_mqtt_temperature(const smart_mqtt *state, const smart_mqtt_cfg *cfg,
    const char *payload, size_t len, uint8_t *out, size_t cap) {
    if (!state || !state->connected || !state->subscribed ||
        !smart_mqtt_config_valid(cfg) || !decimal(payload,len) || !out) return 0;
    char name[96];
    const size_t length=topic(name,cfg->id,"Tindoor/cmd_t");
    const size_t remaining=2+length+len;
    if (cap<remaining+2 || remaining>127) return 0;
    out[0]=0x30;out[1]=(uint8_t)remaining;
    out[2]=(uint8_t)(length>>8);out[3]=(uint8_t)length;
    memcpy(out+4,name,length);
    memcpy(out+4+length,payload,len);
    return remaining+2;
}
