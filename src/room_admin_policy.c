#include "room_admin_policy.h"
#include <string.h>
#define PREFIX "https://"
bool room_admin_origin(const char *s) {
    if (!s || strncmp(s,PREFIX,8)) return false;
    size_t label=0,total=0;
    for (const char *p=s+8;*p;p++) {
        char c=*p;
        if (++total>253) return false;
        if (c=='.') {
            if (!label || p[-1]=='-') return false;
            label=0;
        } else {
            if (!((c>='a'&&c<='z')||(c>='0'&&c<='9')||(c=='-'&&label)) ||
                ++label>63) return false;
        }
    }
    return label && s[8+total-1]!='-';
}
bool room_admin_host(const char *origin,const char *host) {
    return room_admin_origin(origin) && host && !strcmp(host,origin+8);
}
bool room_admin_post(const char *origin,const char *host,const char *from,const char *proof) {
    return room_admin_host(origin,host) && from && !strcmp(origin,from) && proof && !strcmp(proof,"1");
}
static bool digits(const char *s,size_t n,uint32_t max,uint32_t *v) {
    if (!n || n>6 || (n>1&&*s=='0')) return false;
    uint32_t x=0;
    for (size_t i=0;i<n;i++) {
        if (s[i]<'0'||s[i]>'9') return false;
        x=x*10u+(uint32_t)(s[i]-'0');
    }
    if (x>max) return false;
    *v=x;return true;
}
bool room_admin_settings(const char *s,size_t n,room_settings *out) {
    if (!s || !out || !n || n>14) return false;
    const char *p=memchr(s,'\n',n);
    if (!p) return false;
    size_t a=(size_t)(p-s),b=n-a-1;
    const char *corr=p+1;
    bool neg=b&&*corr=='-';
    if (neg) {corr++;b--;}
    uint32_t interval,correction;
    if (!digits(s,a,3600,&interval) || !digits(corr,b,10000,&correction) ||
        (neg&&!correction)) return false;
    room_settings x={interval*1000u,(int32_t)correction*(neg?-1:1)};
    if (!room_settings_valid(x)) return false;
    *out=x;return true;
}
