#ifndef ESP_PLATFORM
#define _POSIX_C_SOURCE 200809L
#endif
/* Offline same-process loopback fixture for host or ESP-IDF. No broker, credentials, external
 * network, controller or production wire protocol. Connection association is a
 * trusted fixture label, not a claim of real authentication. */
#include "room_mqtt_owner.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#ifdef NDEBUG
#error "Assertions must remain enabled for this fixture"
#endif
#ifdef ESP_PLATFORM
#include "esp_netif.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "lwip/inet.h"
#else
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <time.h>
#include <unistd.h>
#endif

enum { FRAME=64 };
typedef struct { uint64_t now; } mock;
static bool wr(void *p,uint8_t c){(void)p;return c==0x94||c==0xfd;}
static bool rd(void *p,uint8_t *f,size_t n){(void)p;assert(n==6);f[0]=0x60;f[1]=0;f[2]=sht40_crc(f[0],f[1]);f[3]=0x80;f[4]=0;f[5]=sht40_crc(f[3],f[4]);return true;}
static void wait_ms(void *p,uint32_t ms){((mock*)p)->now+=ms;}
static uint64_t now_ms(void *p){return ((mock*)p)->now;}
#ifdef ESP_PLATFORM
static uint64_t mono(void){int64_t t=esp_timer_get_time();assert(t>=0);return (uint64_t)t/1000;}
static void until(uint64_t end){while(mono()<end)vTaskDelay(1);}
#else
static uint64_t mono(void){struct timespec t;assert(clock_gettime(CLOCK_MONOTONIC,&t)==0);return (uint64_t)t.tv_sec*1000+(uint64_t)t.tv_nsec/1000000;}
static void until(uint64_t end){while(mono()<end){struct timespec t={0,1000000};while(nanosleep(&t,&t)<0)assert(errno==EINTR);}}
#endif
static void readable(int fd,uint64_t deadline){
#ifdef ESP_PLATFORM
    assert(fd>=LWIP_SOCKET_OFFSET && fd<LWIP_SELECT_MAXNFDS);
#else
    assert(fd>=0 && fd<FD_SETSIZE);
#endif
    for(;;){uint64_t now=mono();assert(now<deadline);uint64_t rem=deadline-now;
        fd_set f;FD_ZERO(&f);FD_SET(fd,&f);
        struct timeval tv={.tv_sec=(long)(rem/1000),.tv_usec=(long)((rem%1000)*1000)};
        int rc=select(fd+1,&f,NULL,NULL,&tv);
        if(rc<0&&errno==EINTR)continue;
        assert(rc==1&&FD_ISSET(fd,&f));return;
    }
}
static void pair(int *sender,int *receiver){int listener=socket(AF_INET,SOCK_STREAM,0);assert(listener>=0);struct sockaddr_in a={0};a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);assert(bind(listener,(struct sockaddr*)&a,sizeof a)==0);assert(listen(listener,1)==0);socklen_t n=sizeof a;assert(getsockname(listener,(struct sockaddr*)&a,&n)==0);*sender=socket(AF_INET,SOCK_STREAM,0);assert(*sender>=0);assert(connect(*sender,(struct sockaddr*)&a,sizeof a)==0);*receiver=accept(listener,NULL,NULL);assert(*receiver>=0);assert(close(listener)==0);
    struct timeval tv={.tv_sec=2,.tv_usec=0};
    assert(setsockopt(*sender,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof tv)==0);
    assert(setsockopt(*receiver,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof tv)==0);
}
static void send_bytes(int fd,const uint8_t *b,size_t n){while(n){ssize_t k=send(fd,b,n,0);if(k<0&&errno==EINTR)continue;assert(k>0);b+=(size_t)k;n-=(size_t)k;}}
static void read_bytes(int fd,uint8_t *b,size_t n){uint64_t deadline=mono()+2000;while(n){readable(fd,deadline);ssize_t got=recv(fd,b,n,0);if(got<0&&errno==EINTR)continue;assert(got>0);b+=(size_t)got;n-=(size_t)got;}}
static void put64(uint8_t *p,uint64_t n){for(unsigned i=0;i<8;++i)p[i]=(uint8_t)(n>>(56-8*i));}
static uint64_t get64(const uint8_t *p){uint64_t n=0;for(unsigned i=0;i<8;++i)n=(n<<8)|p[i];return n;}
static void encode(uint8_t *p,const room_owner_result *r){put64(p,r->id.association);put64(p+8,r->id.ticket);put64(p+16,r->id.settings);put64(p+24,r->id.acquisition);memcpy(p+32,r->sample.temperature,16);memcpy(p+48,r->sample.humidity,16);}
typedef struct {int fd;uint64_t association,ticket,settings,deadline,previous_acquisition;bool pending;} receiver;
static bool accept_frame(receiver *r,int fd,const uint8_t *p,uint64_t now){if(!r->pending)return false;if(now>=r->deadline){r->pending=false;return false;}if(fd!=r->fd||get64(p)!=r->association||get64(p+8)!=r->ticket||get64(p+16)!=r->settings||get64(p+24)<=r->previous_acquisition)return false;r->pending=false;r->previous_acquisition=get64(p+24);return true;}
static room_owner_result acquire(room_mqtt_owner *o,mock *m,uint64_t association,uint64_t ticket){room_bus b={m,wr,rd,wait_ms,now_ms};assert(room_owner_request(o,association,ticket,m->now,500));room_owner_poll(o,&b);room_owner_result r;assert(room_owner_take(o,association,ticket,m->now,&r));assert(room_owner_claim(o,&r,m->now));return r;}
static void run_fixture(void){
    unsigned checks=0;
    for(unsigned mode=0;mode<7;++mode){
        int tx,rx;pair(&tx,&rx);mock m={0};room_mqtt_owner o;room_owner_init(&o);assert(room_owner_configure(&o,1000,0,0));assert(room_owner_bind(&o,1,0));
        receiver r={.fd=rx,.association=1,.ticket=1,.settings=o.settings,.deadline=mono()+1000,.pending=true};
        room_owner_result sample=acquire(&o,&m,1,1);uint8_t wire[FRAME],readback[FRAME];encode(wire,&sample);
        if(mode==2){send_bytes(tx,wire,17);read_bytes(rx,readback,17);until(r.deadline+1);send_bytes(tx,wire+17,FRAME-17);read_bytes(rx,readback+17,FRAME-17);}
        else {send_bytes(tx,wire,FRAME);if(mode==1||mode==6){readable(rx,mono()+2000);if(mode==6){assert(close(tx)==0);tx=-1;}until(r.deadline+1);}read_bytes(rx,readback,FRAME);}
        assert(memcmp(wire,readback,FRAME)==0);
        if(mode==3){r.ticket=2;}
        if(mode==4){r.settings++;}
        int newtx=-1,newrx=-1;if(mode==5){pair(&newtx,&newrx);r.fd=newrx;r.association=2;}
        bool ok=accept_frame(&r,rx,readback,mono());assert(ok==(mode==0));++checks;
        if(mode==0){send_bytes(tx,wire,FRAME);read_bytes(rx,readback,FRAME);assert(!accept_frame(&r,rx,readback,mono()));++checks;}
        if(mode==5){room_owner_disconnect(&o,1,m.now);assert(room_owner_bind(&o,2,m.now));m.now=1000;r.ticket=1;r.deadline=mono()+1000;r.pending=true;sample=acquire(&o,&m,2,1);encode(wire,&sample);send_bytes(newtx,wire,FRAME);read_bytes(newrx,readback,FRAME);assert(accept_frame(&r,newrx,readback,mono()));++checks;assert(close(newtx)==0);assert(close(newrx)==0);}
        if(tx>=0){assert(close(tx)==0);}assert(close(rx)==0);
    }
    printf("MQTT_TCP_PORTABLE_PASS checks=%u modes=7\n",checks);fflush(stdout);
}
#ifdef ESP_PLATFORM
void app_main(void){assert(esp_netif_init()==ESP_OK);run_fixture();}
#else
int main(void){run_fixture();return 0;}
#endif
