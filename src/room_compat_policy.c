#include "room_compat_policy.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
typedef struct { const char *p;size_t n; } word;
static bool d(char c) { return c>='0'&&c<='9'; }
static bool private_ip(const uint8_t a[4]) {
    return a[0]==10 || (a[0]==172&&a[1]>=16&&a[1]<=31) || (a[0]==192&&a[1]==168);
}
static bool ip(word w,uint8_t a[4]) {
    for (unsigned j=0;j<4;j++) {
        unsigned n=0,v=0;
        while (w.n && d(*w.p)) {
            if (++n>3 || (n>1 && w.p[-1]=='0' && n==2 && !v)) return false;
            v=v*10+(unsigned)(*w.p-'0');w.p++;w.n--;
        }
        if (!n || v>255) return false;
        a[j]=(uint8_t)v;
        if (j<3) {
            if (!w.n || *w.p!='.') return false;
            w.p++;w.n--;
        }
    }
    return !w.n && private_ip(a) && a[3] && a[3]!=255;
}
static unsigned nibble(char c) {
    if (d(c)) return (unsigned)(c-'0');
    if (c>='a'&&c<='f') return (unsigned)(c-'a'+10);
    return 256;
}
static bool mac(word w,uint8_t a[6]) {
    if (w.n!=17) return false;
    unsigned nz=0;
    for (unsigned i=0;i<6;i++) {
        unsigned h=nibble(w.p[i*3]),l=nibble(w.p[i*3+1]);
        if (h>15 || l>15 || (i<5&&w.p[i*3+2]!=':')) return false;
        a[i]=(uint8_t)(h*16+l);nz|=a[i];
    }
    return nz && !(a[0]&1);
}
static bool safe_word(word s,char *out,size_t cap,size_t min,bool id) {
    if (s.n<min || s.n>=cap) return false;
    for (size_t i=0;i<s.n;i++) {
        unsigned char c=(unsigned char)s.p[i];
        if (id) {
            if (!(d((char)c)||(c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='-'||c=='_')) return false;
        } else if (c<33 || c>126) return false;
    }
    memcpy(out,s.p,s.n);out[s.n]=0;return true;
}
bool room_compat_parse(room_compat_policy *p,const char *s,size_t n) {
    if (!p) return false;
    *p=(room_compat_policy){0};
    if (!s || !n || n>=192 || memchr(s,0,n)) return false;
    word w[7];
    for (unsigned i=0;i<7;i++) {
        const char *end=memchr(s,'\n',n);
        if ((i==6)==(end!=NULL)) return false;
        size_t used=end?(size_t)(end-s):n;
        w[i]=(word){s,used};
        if (end) {s=end+1;n-=used+1u;}
    }
    static const char tag[]="isolated-mqtt-v1";
    if (w[0].n!=sizeof(tag)-1 || memcmp(w[0].p,tag,sizeof(tag)-1) ||
        !ip(w[1],p->address) || !ip(w[2],p->peer) || !memcmp(p->address,p->peer,4) ||
        !mac(w[3],p->bssid) || !safe_word(w[4],p->controller,sizeof p->controller,1,true) ||
        !safe_word(w[5],p->username,sizeof p->username,1,false) ||
        !safe_word(w[6],p->password,sizeof p->password,12,false)) {
        *p=(room_compat_policy){0};return false;
    }
    return true;
}
bool room_compat_binding(const room_compat_policy *p,const uint8_t address[4],const uint8_t bssid[6]) {
    return p && p->controller[0] && address && bssid &&
           !memcmp(p->address,address,4) && !memcmp(p->bssid,bssid,6);
}
bool room_compat_value(const sht40_sample *s,room_status status,uint64_t now,uint64_t start,
                       uint64_t previous,uint32_t interval,char *out,size_t cap) {
    if (!out || !cap) return false;
    out[0]=0;
    if (status!=ROOM_OK || !s || !s->valid || !isfinite(s->temperature) ||
        s->temperature< -50 || s->temperature>50 || s->measured_ms<=start ||
        s->measured_ms<=previous || now<s->measured_ms || now-s->measured_ms>=2500 ||
        now-s->measured_ms>=interval) return false;
    const unsigned q=(unsigned)(fabs(s->temperature)*1000.0+0.5);
    int n=snprintf(out,cap,"%s%u.%03u",s->temperature<0&&q?"-":"",q/1000u,q%1000u);
    if (n<=0 || (size_t)n>=cap) {out[0]=0;return false;}
    return true;
}
