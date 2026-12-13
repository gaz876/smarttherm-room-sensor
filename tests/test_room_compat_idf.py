"""Run actual C3 compatibility adapter logic against deterministic SDK/socket doubles."""
import os
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parents[1]
def field(b):
    return len(b).to_bytes(2,"big")+b
def frame(code,b):
    assert len(b)<128
    return bytes((code,len(b)))+b
def pub(topic,b):
    return frame(0x31,field(topic)+b)
uid=b"Lab_1"
user=b"mock-credential-user"
secret=b"mock-credential-026"
connect=frame(16,b"\x00\x04MQTT\x04\xe6\x00\x3c"+
              b"".join(field(x) for x in (uid,b"aha/Lab_1/avty_t",b"offline",user,secret)))
stream=connect+pub(b"aha/Lab_1/avty_t",b"online")+pub(b"aha/Lab_1/Lab_1_OT/stat_t",b"ON")+    pub(b"aha/Lab_1/Lab_1_BoilerT/stat_t",b"40.001")+pub(b"aha/Lab_1/Lab_1_Tindoor/cmd_t",b"42")
bad=connect.replace(secret,b"not-authorized-wrong",1) if len(secret)==len(b"not-authorized-wrong") else     connect[:-1]+bytes([connect[-1]^1])
discovery_topic=b"homeassistant/climate/Lab_1/Lab_1_Boiler/config"
def large(topic,total,code=0x31):
    n=total-3
    assert 128<=n<16384
    lead=b'{"name":"'
    pad=n-len(field(topic))-len(lead)-2
    return bytes((code,(n & 127)|128,n>>7))+field(topic)+lead+b"x"*pad+b'"}'
def discovery(total): return large(discovery_topic,total)
# Arbitrary, source-shaped payload lengths (not alleged capture sizes).
good_large=connect+b"".join(discovery(n) for n in (2047,2048,2049,4096,8192))+stream[len(connect):]
denied=[
    discovery(4096)+stream, # not connected
    connect+discovery(8193)+stream[len(connect):],
    connect+large(b"homeassistant/climate/Other/Other_Boiler/config",4096),
    connect+large(b"aha/Lab_1/Lab_1_Tindoor/cmd_t",4096),
    connect+large(discovery_topic,4096,0x33), # not retained QoS 0
    connect+discovery(4096)[:80], # truncated body / deadline
]
def cbytes(b):return ",".join(str(x) for x in b)
headers={
"esp_timer.h":"#include <stdint.h>\nint64_t esp_timer_get_time(void);\n",
"freertos/FreeRTOS.h":r"""
#include <stdint.h>
typedef unsigned TickType_t;
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(p) ((void)(p))
#define portEXIT_CRITICAL(p) ((void)(p))
#define pdMS_TO_TICKS(n) (n)
#define pdPASS 1
""",
"freertos/task.h":r"""
#include "FreeRTOS.h"
void vTaskDelay(TickType_t);
int xTaskCreate(void (*f)(void *),const char *,unsigned,void *,unsigned,void *);
""",
"lwip/sockets.h":r"""
#include <sys/socket.h>
#include <netinet/in.h>
#include <fcntl.h>
#include <unistd.h>
int test_socket(int,int,int);
int test_setsockopt(int,int,int,const void *,socklen_t);
int test_fcntl(int,int,...);
int test_bind(int,const struct sockaddr *,socklen_t);
int test_listen(int,int);
int test_accept(int,struct sockaddr *,socklen_t *);
int test_close(int);
ssize_t test_send(int,const void *,size_t,int);
ssize_t test_recv(int,void *,size_t,int);
#define socket test_socket
#define setsockopt test_setsockopt
#define fcntl test_fcntl
#define bind test_bind
#define listen test_listen
#define accept test_accept
#define close test_close
#define send test_send
#define recv test_recv
"""
}
tail=r"""
static uint64_t ticks=1000;
static unsigned sock_calls,dev_calls,bind_calls,listens,closes,sends,exhausted;
static bool deny_device,expect_reading;
static size_t read_at,src_n,chunk=7;
static bool hold_open;
static const uint8_t *input_src;
int64_t esp_timer_get_time(void) { return (int64_t)(ticks*1000u); }
void vTaskDelay(TickType_t n) {ticks+=n;}
int xTaskCreate(void (*f)(void *),const char *name,unsigned stack,void *arg,unsigned prio,void *id) {
    assert(f && !strcmp(name,"room_compat") && stack==4096u && !arg && prio==3u && !id);
    return pdPASS;
}
int test_socket(int af,int type,int proto) {
    assert(af==AF_INET && type==SOCK_STREAM && proto==IPPROTO_TCP);
    ++sock_calls;return 3;
}
int test_setsockopt(int fd,int lvl,int opt,const void *v,socklen_t sz) {
    assert(fd==3 && lvl==SOL_SOCKET && opt==SO_BINDTODEVICE && sz==sizeof(struct ifreq));
    assert(!strcmp(((const struct ifreq *)v)->ifr_name,"st0"));
    dev_calls++;return deny_device?-1:0;
}
int test_fcntl(int fd,int op,...) {
    assert((fd==3||fd==4)&&(op==F_GETFL||op==F_SETFL));return 0;
}
int test_bind(int fd,const struct sockaddr *p,socklen_t n) {
    assert(fd==3 && p->sa_family==AF_INET && n==sizeof(struct sockaddr_in));
    const struct sockaddr_in *a=(const struct sockaddr_in *)p;
    const uint8_t expect[]={192,168,10,2};
    assert(a->sin_port==htons(1883) && !memcmp(expect,&a->sin_addr.s_addr,4));
    bind_calls++;return 0;
}
int test_listen(int fd,int backlog) {assert(fd==3 && backlog==1);listens++;return 0;}
int test_accept(int fd,struct sockaddr *a,socklen_t *n) {(void)a;(void)n;assert(fd==3);return -1;}
int test_close(int fd) {assert(fd==3||fd==4);closes++;return 0;}
ssize_t test_send(int fd,const void *buf,size_t n,int flags) {
    (void)flags;const uint8_t *b=buf;
    assert(fd==4 && n==4 && b[0]==0x20 && b[1]==2 && !b[2] && b[3]==(expect_reading?0:4));
    ++sends;return (ssize_t)n;
}
ssize_t test_recv(int fd,void *buf,size_t n,int flags) {
    assert(fd==4 && n && flags==0);
    if (read_at<src_n) {
        size_t k=src_n-read_at;
        if(k>chunk)k=chunk;
        if(k>n)k=n;
        memcpy(buf,input_src+read_at,k);read_at+=k;
        return (ssize_t)k;
    }
    if (hold_open) {++exhausted;errno=EAGAIN;return -1;}
    int32_t x[ROOM_BOILER_COUNT]={0};
    assert(room_compat_boiler(ticks,65000,x)==(expect_reading?1u:0u));
    if (expect_reading) assert(x[ROOM_FLOW]==40001);
    ++exhausted;errno=EAGAIN;
    ticks+=150000u; /* finite missing-peer deadline */
    return -1;
}
int main(void) {
    const char blob[]="isolated-mqtt-v1\n192.168.10.2\n192.168.11.3\n02:00:00:00:00:01\nLab_1\nmock-credential-user\nmock-credential-026";
    room_compat_policy p;
    assert(room_compat_parse(&p,blob,sizeof blob-1));
    assert(room_compat_start(&p) && !room_compat_start(&p));
    assert(room_compat_configured() && !c.live);
    const uint8_t wrong[6]={2,0,0,0,0,2};
    room_compat_link("st0",p.address,wrong);assert(!c.live);
    room_compat_link("st0",p.address,p.bssid);assert(c.live && c.epoch);
    deny_device=true;
    assert(open_listener("st0")==-1);
    assert(sock_calls==1 && dev_calls==1 && bind_calls==0 && listens==0 && closes==1);
    deny_device=false;
    assert(open_listener("st0")==3 && bind_calls==1 && listens==1);
    input_src=bad_stream;src_n=sizeof bad_stream;
    serve(4,c.epoch,1);
    assert(sends==1 && exhausted==0);
    input_src=good_stream;src_n=sizeof good_stream;read_at=0;expect_reading=true;
    serve(4,c.epoch,2);
    assert(sends==2 && exhausted==1);
    chunk=1; /* isolated header and topic bytes, then varying chunk lengths */
    size_t total=0;
    const smart_mqtt yes={.connected=true};
    const smart_mqtt_cfg cfg={"Lab_1","mock-credential-user","mock-credential-026"};
    for (size_t i=3;i<5+sizeof("homeassistant/climate/Lab_1/Lab_1_Boiler/config")-1;++i)
        assert(smart_mqtt_discard_prefix(&yes,&cfg,standalone_large,i,&total)==SMART_MQTT_FRAME_INCOMPLETE);
    for (size_t z=0;z<2;z++) {
        chunk=z?2048:197;
        input_src=large_stream;src_n=sizeof large_stream;read_at=0;exhausted=0;
        serve(4,c.epoch,3+z);
        assert(read_at==src_n && exhausted==1);
    }
    for (size_t i=0;i<sizeof blocked/sizeof blocked[0];++i) {
        c.snapshot=(room_buderus){0};
        unsigned before=sends;
        chunk=97;read_at=0;exhausted=0;
        input_src=blocked[i].bytes;src_n=blocked[i].len;
        hold_open=i==sizeof blocked/sizeof blocked[0]-1;
        uint64_t started=ticks;
        serve(4,c.epoch,10+i);
        assert(sends==before+(i!=0));
        if (hold_open) assert(exhausted && ticks-started<3500);
        else assert(!exhausted && read_at<src_n);
        int32_t check[ROOM_BOILER_COUNT]={0};
        assert(!room_compat_boiler(ticks,65000,check));
    }
    unsigned rev=c.epoch;
    room_compat_link(NULL,NULL,NULL);
    int32_t x[ROOM_BOILER_COUNT]={-1};
    assert(!c.live && c.epoch!=rev && !room_compat_boiler(ticks,65000,x) && !x[0]);
    room_compat_link("st0",p.address,p.bssid);
    assert(c.live && !room_compat_boiler(ticks,65000,x));
    puts("ROOM_COMPAT_ADAPTER_PASS no socket fallback, partial I/O, auth, expiry, link revoke; discovery 2047/2048/2049/4096/8192, coalescing and rejects");
}
"""
with tempfile.TemporaryDirectory() as d:
    p=Path(d)
    for k,v in headers.items():
        out=p/k;out.parent.mkdir(parents=True,exist_ok=True);out.write_text(v)
    src=p/"test.c"
    arrays="".join(f"static const uint8_t denied{i}[] = {{{cbytes(b)}}};\n" for i,b in enumerate(denied))
    arrays+="static const struct {const uint8_t *bytes;size_t len;} blocked[]={"+ \
        ",".join(f"{{denied{i},sizeof denied{i}}}" for i in range(len(denied)))+"};\n"
    src.write_text(
        '#define _DEFAULT_SOURCE\n#include <assert.h>\n#include <stdio.h>\n#include "room_compat_idf.c"\n'+
        f"static const uint8_t good_stream[] = {{{cbytes(stream)}}};\n"+
        f"static const uint8_t bad_stream[] = {{{cbytes(bad)}}};\n"+
        f"static const uint8_t large_stream[] = {{{cbytes(good_large)}}};\n"+
        f"static const uint8_t standalone_large[] = {{{cbytes(discovery(4096))}}};\n"+
        arrays+tail)
    inc=["-I"+str(x) for x in (p,root/"src",root/"main",root/"experiments/telemetry")]
    subprocess.run([os.environ.get("CC","cc"),"-std=c11","-Wall","-Wextra","-Werror","-pedantic",
       "-fsanitize=undefined","-fno-sanitize-recover=all",*inc,src,root/"src/smart_mqtt.c",
       root/"src/room_compat_policy.c",root/"experiments/telemetry/room_buderus.c",
       "-lm","-o",p/"test"],check=True)
    res=subprocess.run([p/"test"],check=True,timeout=10,capture_output=True)
    assert user not in res.stdout+res.stderr and secret not in res.stdout+res.stderr
    print(res.stdout.decode(),end="")
