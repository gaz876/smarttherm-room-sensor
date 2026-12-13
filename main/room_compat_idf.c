#include "room_compat_idf.h"
#include "smart_mqtt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include <errno.h>
#include <fcntl.h>
#include <net/if.h>
#include <stdatomic.h>
#include <string.h>
#include <unistd.h>

static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
static struct {
    room_compat_policy policy;
    bool started,live;
    unsigned epoch;
    char sta[IFNAMSIZ];
    room_buderus snapshot;
} c;
static const unsigned PORT=1883,SLICE_MS=25;
static uint64_t now_ms(void) { return (uint64_t)(esp_timer_get_time()/1000); }
static void pause_ms(unsigned n) {
    TickType_t t=pdMS_TO_TICKS(n);
    vTaskDelay(t?t:1);
}
static bool active(unsigned epoch) {
    portENTER_CRITICAL(&guard);
    bool ok=c.live && c.epoch==epoch;
    portEXIT_CRITICAL(&guard);
    return ok;
}
void room_compat_link(const char *sta,const uint8_t ip[4],const uint8_t bssid[6]) {
    portENTER_CRITICAL(&guard);
    if (!c.started) {portEXIT_CRITICAL(&guard);return;}
    bool next=sta && *sta && strnlen(sta,sizeof c.sta)<sizeof c.sta &&
              room_compat_binding(&c.policy,ip,bssid);
    if (next!=c.live || (next&&strcmp(c.sta,sta))) {
        if (c.epoch==UINT32_MAX) next=false;
        else c.epoch++;
        c.live=next;
        memset(c.sta,0,sizeof c.sta);
        if (next) memcpy(c.sta,sta,strlen(sta));
        c.snapshot=(room_buderus){0};
    }
    portEXIT_CRITICAL(&guard);
}
bool room_compat_configured(void) {
    portENTER_CRITICAL(&guard);
    const bool ready=c.started;
    portEXIT_CRITICAL(&guard);
    return ready;
}
uint32_t room_compat_boiler(uint64_t now,uint64_t age,int32_t out[ROOM_BOILER_COUNT]) {
    if (!out) return 0;
    room_buderus b;
    portENTER_CRITICAL(&guard);
    b=c.live?c.snapshot:(room_buderus){0};
    portEXIT_CRITICAL(&guard);
    return room_buderus_read(&b,now,age,out);
}
static int nonblocking(int fd) {
    int flags=fcntl(fd,F_GETFL,0);
    return flags<0 ? -1 : fcntl(fd,F_SETFL,flags|O_NONBLOCK);
}
static int open_listener(const char *name) {
    int fd=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    if (fd<0) return -1;
    struct sockaddr_in local={.sin_family=AF_INET,.sin_port=htons((uint16_t)PORT)};
    memcpy(&local.sin_addr.s_addr,c.policy.address,4);
    struct ifreq iface={0};
    memcpy(iface.ifr_name,name,strnlen(name,sizeof iface.ifr_name));
    /* Dual guard. Never retry with INADDR_ANY, AF_INET6 or unbound routing.
     * Failure to enforce the named STA netif closes the listener. */
    if (setsockopt(fd,SOL_SOCKET,SO_BINDTODEVICE,&iface,sizeof iface)<0 ||
        nonblocking(fd)<0 || bind(fd,(struct sockaddr *)&local,sizeof local)<0 ||
        listen(fd,1)<0) {close(fd);return -1;}
    return fd;
}
typedef struct { room_buderus cache; uint64_t generation; unsigned epoch; } peer_state;
static void telemetry(void *arg,const char *topic,size_t topic_len,
                     const char *payload,size_t len,bool retained) {
    (void)retained; /* one directly authenticated publisher, not replay */
    peer_state *b=arg;
    if (!active(b->epoch)) return;
    (void)room_buderus_feed(&b->cache,b->generation,now_ms(),topic,topic_len,
                           (const char *)payload,len,false);
    portENTER_CRITICAL(&guard);
    if (c.live && c.epoch==b->epoch) c.snapshot=b->cache;
    portEXIT_CRITICAL(&guard);
}
static bool reply(int fd,unsigned epoch,const uint8_t *p,size_t n) {
    /* No asynchronous queue; partial writes or backpressure retire the client. */
    return !n || (active(epoch) && send(fd,p,n,0)==(ssize_t)n);
}
static void serve(int fd,unsigned epoch,uint64_t generation) {
    static uint8_t buf[SMART_MQTT_PACKET_CAP];
    static uint8_t out[SMART_MQTT_REPLY_CAP];
    smart_mqtt session={0};
    const smart_mqtt_cfg cfg={.id=c.policy.controller,.username=c.policy.username,.password=c.policy.password};
    peer_state peer={.generation=generation,.epoch=epoch};
    uint64_t started=now_ms(),last=started,first=started;
    size_t n=0,skip=0;
    while (active(epoch)) {
        const uint64_t now=now_ms();
        const uint64_t life=session.connected ? ((uint64_t)session.keepalive_seconds*1500u) : 4000u;
        if (now<last || now-last>=life || ((n || skip) && (now<first || now-first>=3000u))) break;
        if (skip) {
            /* Never read past the declared body; the next MQTT frame stays
             * in the socket even when TCP splits or coalesces writes. */
            size_t want=skip<sizeof buf?skip:sizeof buf;
            int k=recv(fd,buf,want,0);
            if (k>0) {
                skip-=(size_t)k;
                if (!skip) last=now;
            } else if (k==0 || (errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR)) break;
            pause_ms(SLICE_MS);
            continue;
        }
        size_t used=0;
        smart_mqtt_framing st=smart_mqtt_frame_size(buf,n,&used);
        if (st==SMART_MQTT_FRAME_INVALID) {
            st=smart_mqtt_discard_prefix(&session,&cfg,buf,n,&used);
            if (st==SMART_MQTT_FRAME_INVALID) break;
            if (st==SMART_MQTT_FRAME_COMPLETE) {
                /* No payload can enter policy, telemetry, replies or logs. */
                skip=used-n; /* used > buffer capacity >= n */
                n=0;
                pause_ms(SLICE_MS);
                continue;
            }
        }
        if (st==SMART_MQTT_FRAME_COMPLETE) {
            size_t reply_n=0;
            const bool before=session.connected;
            smart_mqtt_result result=smart_mqtt_rx(&session,&cfg,buf,used,out,&reply_n,telemetry,&peer);
            if (result==SMART_MQTT_CLOSE || result==SMART_MQTT_DISCONNECT || !reply(fd,epoch,out,reply_n)) break;
            if (result==SMART_MQTT_REFUSE) break;
            if (!before && session.connected && !room_buderus_bind(&peer.cache,cfg.id,generation,now)) break;
            last=now;
            memmove(buf,buf+used,n-used);
            n-=used;
            first=now;
        } else {
            if (n==sizeof buf) break;
            int k=recv(fd,buf+n,sizeof buf-n,0);
            if (k>0) {
                if (!n) first=now;
                n+=(size_t)k;
            } else if (k==0 || (errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR)) break;
        }
        /* Bounded work per scheduling quantum even under flood. No heater
         * publish path in the equipment build; only synthetic tests encode it. */
        pause_ms(SLICE_MS);
    }
    memset(buf,0,sizeof buf); /* do not retain credentials/payloads */
    memset(out,0,sizeof out);
}
static void listen_task(void *arg) {
    (void)arg;
    uint64_t generation=0;
    for (;;) {
        char sta[IFNAMSIZ];
        unsigned epoch=0;
        portENTER_CRITICAL(&guard);
        if (c.live) {memcpy(sta,c.sta,sizeof sta);epoch=c.epoch;}
        portEXIT_CRITICAL(&guard);
        if (!epoch) {pause_ms(200);continue;}
        const int server=open_listener(sta);
        if (server<0) {pause_ms(2000);continue;}
        while (active(epoch) && generation<UINT64_MAX) {
            struct sockaddr_in remote={0};
            socklen_t len=sizeof remote;
            int fd=accept(server,(struct sockaddr *)&remote,&len);
            if (fd<0) {
                if (errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR) break;
                pause_ms(SLICE_MS);continue;
            }
            if (len>=sizeof remote && remote.sin_family==AF_INET &&
                !memcmp(&remote.sin_addr.s_addr,c.policy.peer,4) && active(epoch) && nonblocking(fd)==0)
                serve(fd,epoch,++generation);
            close(fd);
            portENTER_CRITICAL(&guard);
            if (c.epoch==epoch) c.snapshot=(room_buderus){0};
            portEXIT_CRITICAL(&guard);
            pause_ms(150); /* no rapid failed-auth restart loop */
        }
        close(server);
        pause_ms(500);
    }
}
bool room_compat_start(const room_compat_policy *p) {
    if (!p || !p->controller[0] || c.started) return false;
    c.policy=*p;
    if (xTaskCreate(listen_task,"room_compat",4096,NULL,3,NULL)!=pdPASS) {
        memset(&c.policy,0,sizeof c.policy);return false;
    }
    portENTER_CRITICAL(&guard);
    c.started=true;
    portEXIT_CRITICAL(&guard);
    return true;
}
