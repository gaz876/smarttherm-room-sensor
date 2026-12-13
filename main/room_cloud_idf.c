#include "room_cloud_idf.h"
#include "room_runtime.h"
#include "room_wire.h"
#include "sdkconfig.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#if defined(CONFIG_MBEDTLS_CERTIFICATE_BUNDLE) && defined(CONFIG_MBEDTLS_HAVE_TIME_DATE)
#include "esp_crt_bundle.h"
#include "esp_random.h"
#include "esp_tls.h"
#include "lwip/dns.h"
#include "lwip/tcpip.h"
#endif

#define CLOUD_ROUTE "/room/v1/telemetry"
#define HOST_MAX 95u
#define TOKEN_LEN 64u
static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
static struct {
    char host[HOST_MAX+1],token[TOKEN_LEN+1];
    uint64_t generation, route_epoch, boiler_expiry;
    int32_t boiler[ROOM_BOILER_COUNT];
    uint32_t boiler_mask;
    bool started,enabled,station,clock;
    room_cloud_diag diag;
} ctl;
static uint64_t now_ms(void) { return (uint64_t)(esp_timer_get_time()/1000); }
static void wipe(void *ptr,size_t n) {
    volatile unsigned char *p=ptr;
    while (n--) *p++=0;
}
static bool validate(const char *url,const char *token,char host[HOST_MAX+1]) {
    static const char prefix[]="https://";
    if (!url || !token || strncmp(url,prefix,sizeof prefix-1)!=0) return false;
    const char *p=url+sizeof prefix-1;
    size_t i=0,label=0;
    bool dot=false,letter=false;
    while (p[i] && p[i]!='/' && i<HOST_MAX) {
        char c=p[i];
        if (c=='.') {
            if (!label || p[i-1]=='-') return false;
            label=0;dot=true;
        } else {
            if (!((c>='a'&&c<='z')||(c>='0'&&c<='9')||(c=='-'&&label))) return false;
            if (++label>63) return false;
            letter|=c>='a'&&c<='z';
        }
        ++i;
    }
    if (!dot || !letter || !label || p[i-1]=='-' || strcmp(p+i,CLOUD_ROUTE)!=0) return false;
    bool nonzero=false;
    for (size_t j=0;j<TOKEN_LEN;j++) {
        char c=token[j];
        if (!((c>='a'&&c<='f')||(c>='0'&&c<='9'))) return false;
        nonzero|=c!='0';
    }
    if (!nonzero || token[TOKEN_LEN]) return false;
    memcpy(host,p,i); host[i]=0;
    return true;
}
bool room_cloud_idf_configure(const char *url,const char *token) {
    char host[HOST_MAX+1]={0};
    if ((url || token) && !validate(url,token,host)) return false;
    portENTER_CRITICAL(&guard);
    bool ok=ctl.generation!=UINT64_MAX;
    ctl.enabled=false;
    wipe(ctl.token,sizeof ctl.token);
    memset(ctl.host,0,sizeof ctl.host);
    if (ok) {
        ctl.generation++;
        if (token) { memcpy(ctl.host,host,sizeof host); memcpy(ctl.token,token,sizeof ctl.token); }
    }
    portEXIT_CRITICAL(&guard);
    return ok;
}
bool room_cloud_idf_enable(bool on) {
    portENTER_CRITICAL(&guard);
    bool ok=!on || (ctl.started && ctl.host[0] && ctl.token[0] && ctl.generation!=UINT64_MAX);
    if (ok && ctl.enabled!=on) {
        ctl.enabled=on;
        if (ctl.generation!=UINT64_MAX) ctl.generation++;
    }
    portEXIT_CRITICAL(&guard);
    return ok;
}
void room_cloud_idf_link(bool sta_has_ip,bool clock_ready) {
    portENTER_CRITICAL(&guard);
    if (ctl.station!=sta_has_ip || ctl.clock!=clock_ready) {
        if (ctl.route_epoch!=UINT64_MAX) ctl.route_epoch++;
        ctl.station=sta_has_ip && ctl.route_epoch!=UINT64_MAX;
        ctl.clock=clock_ready && ctl.route_epoch!=UINT64_MAX;
        if (!ctl.station) ctl.boiler_mask=0;
    }
    portEXIT_CRITICAL(&guard);
}
bool room_cloud_idf_boiler(uint32_t mask,const int32_t val[ROOM_BOILER_COUNT],uint64_t until) {
    static const int32_t lo[ROOM_BOILER_COUNT]={-40000,-40000,0,0,0};
    static const int32_t hi[ROOM_BOILER_COUNT]={150000,150000,100000,1,1};
    const uint64_t now=now_ms();
    if (mask>=(UINT32_C(1)<<ROOM_BOILER_COUNT) ||
        (mask && (!val || until<=now || until-now>UINT64_C(120000)))) return false;
    for (unsigned i=0;i<ROOM_BOILER_COUNT;i++)
        if ((mask&(UINT32_C(1)<<i)) && (val[i]<lo[i] || val[i]>hi[i])) return false;
    portENTER_CRITICAL(&guard);
    ctl.boiler_mask=mask; ctl.boiler_expiry=until;
    if (mask) memcpy(ctl.boiler,val,sizeof ctl.boiler);
    else memset(ctl.boiler,0,sizeof ctl.boiler);
    portEXIT_CRITICAL(&guard);
    return true;
}
void room_cloud_idf_status(room_cloud_diag *out) {
    if (!out) return;
    portENTER_CRITICAL(&guard);
    *out=ctl.diag; out->configured=ctl.host[0]!=0; out->enabled=ctl.enabled;
    if (!ctl.enabled) { out->pending=0; out->held=false; }
    out->online=ctl.station&&ctl.clock;
    portEXIT_CRITICAL(&guard);
}

#if defined(CONFIG_MBEDTLS_CERTIFICATE_BUNDLE) && defined(CONFIG_MBEDTLS_HAVE_TIME_DATE)
#define ATTEMPT_MS UINT64_C(12000)
typedef struct { uint64_t revision,route; } lease;
typedef struct { uint64_t sequence; uint32_t mask; int32_t val[ROOM_BOILER_COUNT]; } boiler_extra;
/* Only the worker touches these queues; callback uses a separate DNS mailbox. */
static room_cloud_queue queue;
static boiler_extra extra[ROOM_CLOUD_CAPACITY];
static struct { int state; lease owner; char name[HOST_MAX+1],ip[16]; } dns;
static bool allowed_locked(lease l) {
    return ctl.enabled && ctl.station && ctl.clock && ctl.generation==l.revision && ctl.route_epoch==l.route;
}
static bool allowed(lease l,uint64_t deadline) {
    if (now_ms()>=deadline) return false;
    portENTER_CRITICAL(&guard);
    bool ok=allowed_locked(l);
    portEXIT_CRITICAL(&guard);
    return ok;
}
static void wait_tick(void) { vTaskDelay(1); }
static void resolved(const char *name,const ip_addr_t *ip,void *arg) {
    (void)name; (void)arg;
    char addr[16]={0};
    if (ip && IP_IS_V4(ip)) (void)ip4addr_ntoa_r(ip_2_ip4(ip),addr,sizeof addr);
    portENTER_CRITICAL(&guard);
    if (dns.state==1) { memcpy(dns.ip,addr,sizeof addr); dns.state=2; }
    portEXIT_CRITICAL(&guard);
}
static void resolve_cb(void *arg) {
    (void)arg;
    portENTER_CRITICAL(&guard);
    bool ok=allowed_locked(dns.owner);
    portEXIT_CRITICAL(&guard);
    if (!ok) { resolved(NULL,NULL,NULL);return; }
    ip_addr_t addr;
    const err_t e=dns_gethostbyname_addrtype(dns.name,&addr,resolved,NULL,LWIP_DNS_ADDRTYPE_IPV4);
    if (e==ERR_OK) resolved(NULL,&addr,NULL);
    else if (e!=ERR_INPROGRESS) resolved(NULL,NULL,NULL);
}
static bool resolve(lease l,const char *host,uint64_t end,char out[16]) {
    portENTER_CRITICAL(&guard);
    const bool own=dns.state!=1;
    if (own) { dns.state=1; dns.owner=l; strcpy(dns.name,host); }
    portEXIT_CRITICAL(&guard);
    if (!own) return false; /* A timed-out resolver callback still owns its static slot. */
    if (tcpip_try_callback(resolve_cb,NULL)!=ERR_OK) { resolved(NULL,NULL,NULL);return false; }
    while (allowed(l,end)) {
        portENTER_CRITICAL(&guard);
        const bool done=dns.state==2;
        if (done) { memcpy(out,dns.ip,sizeof dns.ip); dns.state=0; }
        portEXIT_CRITICAL(&guard);
        if (done) return out[0]!=0;
        wait_tick();
    }
    return false;
}
static bool retry_io(ssize_t n) {
    return n==ESP_TLS_ERR_SSL_WANT_READ || n==ESP_TLS_ERR_SSL_WANT_WRITE;
}
static bool send_all(esp_tls_t *t,lease l,uint64_t end,const char *p,size_t n) {
    while (n && allowed(l,end)) {
        ssize_t step=esp_tls_conn_write(t,p,n);
        if (step>0 && (size_t)step<=n) { p+=step; n-=(size_t)step; }
        else if (retry_io(step)) wait_tick();
        else return false;
    }
    return n==0;
}
static unsigned response_code(esp_tls_t *t,lease l,uint64_t end) {
    /* The endpoint returns an empty 204. Do not fetch any response body. */
    char h[1537]; size_t used=0;
    while (used<sizeof h-1 && allowed(l,end)) {
        ssize_t n=esp_tls_conn_read(t,h+used,sizeof h-1-used);
        if (retry_io(n)) { wait_tick(); continue; }
        if (n<=0 || (size_t)n>sizeof h-1-used) return 0;
        size_t start=used>3?used-3:0;
        used+=(size_t)n;
        for (size_t i=start;i+3<used;i++) {
            if (memcmp(h+i,"\r\n\r\n",4)!=0) continue;
            if (i<12 || memcmp(h,"HTTP/1.1 ",9)!=0) return 0;
            unsigned code=0;
            for (size_t j=9;j<12;j++) {
                if (h[j]<'0' || h[j]>'9') return 0;
                code=code*10+(unsigned)(h[j]-'0');
            }
            if (h[12]!=' ' && h[12]!='\r') return 0;
            if (code==204 && used!=i+4) return 0;
            return code;
        }
    }
    return 0;
}
static room_cloud_result post(lease l,const char *body,size_t length) {
    const uint64_t end=now_ms()+ATTEMPT_MS;
    char host[HOST_MAX+1],token[TOKEN_LEN+1],request[384],ip[16]={0};
    room_cloud_result result=ROOM_CLOUD_RETRY;
    esp_tls_t *tls=NULL;
    portENTER_CRITICAL(&guard);
    bool ok=allowed_locked(l);
    if (ok) { memcpy(host,ctl.host,sizeof host); memcpy(token,ctl.token,sizeof token); }
    portEXIT_CRITICAL(&guard);
    if (!ok) return result;
    if (!resolve(l,host,end,ip) || !allowed(l,end)) goto done;
    tls=esp_tls_init();
    if (!tls) goto done;
    /* The IP is not a trust input: set both SNI and verification to the DNS name. */
    const uint64_t before_connect=now_ms();
    if (before_connect>=end) goto done;
    const uint64_t left=end-before_connect;
    const esp_tls_cfg_t cfg={.non_block=true,.timeout_ms=(int)(left<1500u?left:1500u),
        .addr_family=ESP_TLS_AF_INET,.common_name=host,.skip_common_name=false,
        .crt_bundle_attach=esp_crt_bundle_attach};
    int connected=0;
    while (allowed(l,end)) {
        connected=esp_tls_conn_new_async(ip,(int)strlen(ip),443,&cfg,tls);
        if (connected!=0) break;
        /* In pinned IDF a TCP select timeout leaves its fdsets empty, unlike
         * a handshake WANT_READ. Retry with a new connection, not empty select. */
        esp_tls_conn_state_t state;
        if (esp_tls_get_conn_state(tls,&state)!=ESP_OK || state==ESP_TLS_CONNECTING) break;
        wait_tick();
    }
    if (connected!=1 || !allowed(l,end)) goto done;
    const int n=snprintf(request,sizeof request,
        "POST " CLOUD_ROUTE " HTTP/1.1\r\nHost: %s\r\nAuthorization: Bearer %s\r\n"
        "Content-Type: application/json\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
        host,token,length);
    if (n<=0 || (size_t)n>=sizeof request ||
        !send_all(tls,l,end,request,(size_t)n) || !send_all(tls,l,end,body,length)) goto done;
    const unsigned code=response_code(tls,l,end);
    if (!allowed(l,end)) goto done;
    if (code==204) result=ROOM_CLOUD_ACK;
    else if (code>=300 && code<500 && code!=408 && code!=429) result=ROOM_CLOUD_AUTH_HOLD;
done:
    wipe(token,sizeof token); wipe(request,sizeof request);
    if (tls) (void)esp_tls_conn_destroy(tls);
    return result;
}
static bool boot_id(char out[33]) {
    unsigned char seed[16];
    static const char h[]="0123456789abcdef";
    unsigned a=0;
    esp_fill_random(seed,sizeof seed); /* called only with active STA network */
    for (unsigned i=0;i<sizeof seed;i++) {
        a|=seed[i];out[2*i]=h[seed[i]>>4];out[2*i+1]=h[seed[i]&15];
    }
    out[32]=0;wipe(seed,sizeof seed);
    if (!a) { wipe(out,33);return false; }
    return true;
}
static void run(void *arg) {
    (void)arg;
    char boot[33]={0};
    uint64_t seen=UINT64_MAX;
    for (;;) {
        uint64_t now=now_ms();
        portENTER_CRITICAL(&guard);
        lease l={ctl.generation,ctl.route_epoch};
        bool enabled=ctl.enabled,online=ctl.station&&ctl.clock;
        portEXIT_CRITICAL(&guard);
        if (seen!=l.revision) {
            (void)room_cloud_enable(&queue,false,now);
            memset(extra,0,sizeof extra);seen=l.revision;
        }
        (void)room_cloud_enable(&queue,enabled,now);
        if (enabled && now>=queue.next_sample) {
            sht40_sample sample={0};room_settings_result settings=ROOM_SETTINGS_IO_ERROR;
            room_status status=room_runtime_snapshot(&sample,&settings);
            if (settings!=ROOM_SETTINGS_OK && settings!=ROOM_SETTINGS_MISSING) status=ROOM_NOT_READY;
            now=now_ms();
            if (room_cloud_capture(&queue,now,status,&sample)) {
                boiler_extra *e=&extra[queue.sequence%ROOM_CLOUD_CAPACITY];
                *e=(boiler_extra){.sequence=queue.sequence};
                portENTER_CRITICAL(&guard);
                if (ctl.generation==l.revision && ctl.boiler_expiry>now) {
                    e->mask=ctl.boiler_mask;memcpy(e->val,ctl.boiler,sizeof e->val);
                }
                portEXIT_CRITICAL(&guard);
            }
        }
        room_cloud_record record;
        if (online && time(NULL)>=(time_t)1735689600 && allowed(l,now+ATTEMPT_MS) &&
            (boot[0] || boot_id(boot)) && room_cloud_take(&queue,now,true,&record)) {
            const boiler_extra *e=&extra[record.sequence%ROOM_CLOUD_CAPACITY];
            char body[1025];
            const size_t n=e->sequence==record.sequence?room_wire(&record,boot,e->mask,e->val,body,sizeof body):0;
            room_cloud_result status=n?post(l,body,n):ROOM_CLOUD_AUTH_HOLD;
            wipe(body,sizeof body);
            (void)room_cloud_finish(&queue,now_ms(),record.sequence,status,(uint32_t)now);
        }
        portENTER_CRITICAL(&guard);
        ctl.diag.pending=queue.count;ctl.diag.dropped=queue.dropped;ctl.diag.held=queue.auth_hold;
        portEXIT_CRITICAL(&guard);
        vTaskDelay(pdMS_TO_TICKS(100)>0?pdMS_TO_TICKS(100):1);
    }
}
#endif
bool room_cloud_idf_start(void) {
#if defined(CONFIG_MBEDTLS_CERTIFICATE_BUNDLE) && defined(CONFIG_MBEDTLS_HAVE_TIME_DATE)
    portENTER_CRITICAL(&guard);
    if (ctl.started) { portEXIT_CRITICAL(&guard); return false; }
    ctl.started=true;
    portEXIT_CRITICAL(&guard);
    if (xTaskCreate(run,"room_cloud",8192,NULL,2,NULL)==pdPASS) return true;
    portENTER_CRITICAL(&guard);
    ctl.started=false;ctl.enabled=false;
    portEXIT_CRITICAL(&guard);
#endif
    return false;
}
