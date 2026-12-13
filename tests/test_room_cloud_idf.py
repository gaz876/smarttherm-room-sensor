#!/usr/bin/env python3
"""Isolated test of the ESP-IDF cloud task's own parser and transport logic.
SDK calls are synthetic here; the target build checks the actual SDK types.
No Wi-Fi, DNS, HTTP, TLS network or provider resource is opened.
"""
from pathlib import Path
import os
import re
import subprocess
import tempfile

root=Path(__file__).resolve().parents[1]
stubs=r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <sys/types.h>
#include "room_cloud_idf.h"
#include "room_runtime.h"
#include "room_wire.h"
#define CONFIG_MBEDTLS_CERTIFICATE_BUNDLE 1
#define CONFIG_MBEDTLS_HAVE_TIME_DATE 1
#define portMUX_INITIALIZER_UNLOCKED 0
typedef int portMUX_TYPE;
#define portENTER_CRITICAL(p) ((void)(p))
#define portEXIT_CRITICAL(p) ((void)(p))
static uint64_t fake_ms=10;
static bool dropped_route, no_dns, bad_cert, slow_tcp, fail_task;
static void vTaskDelay(unsigned ticks) { assert(ticks); fake_ms+=200; }
#define pdMS_TO_TICKS(n) (n)
#define pdPASS 1
static int xTaskCreate(void (*f)(void*),const char* name,unsigned stack,void*a,unsigned prio,void*b) {
    (void)a;(void)b; assert(f&&name&&stack&&prio); return !fail_task;
}
static int64_t esp_timer_get_time(void) { return (int64_t)(1000u*fake_ms); }
room_status room_runtime_snapshot(sht40_sample *s,room_settings_result *r) {
    (void)s;*r=ROOM_SETTINGS_MISSING;return ROOM_NOT_READY;
}
typedef struct { uint32_t v; } ip_addr_t;
#define IP_IS_V4(x) ((x)!=NULL)
#define ip_2_ip4(x) (x)
static char *ip4addr_ntoa_r(const ip_addr_t *a,char*b,int n) {
    assert(a&&n>=10);return strcpy(b,"192.0.2.1");
}
typedef int err_t;
typedef void (*dns_found_callback)(const char*,const ip_addr_t*,void*);
#define LWIP_DNS_ADDRTYPE_IPV4 0
#define ERR_INPROGRESS -5
#define ERR_OK 0
static err_t tcpip_try_callback(void (*f)(void*),void*p) { f(p);return ERR_OK; }
static err_t dns_gethostbyname_addrtype(const char*h,ip_addr_t*a,dns_found_callback b,void*c,uint8_t v){
    assert(strcmp(h,"lab.example")==0 && v==LWIP_DNS_ADDRTYPE_IPV4);
    (void)b;(void)c;a->v=1;return no_dns?ERR_INPROGRESS:ERR_OK;
}
typedef enum { ESP_TLS_CONNECTING,ESP_TLS_HANDSHAKE } esp_tls_conn_state_t;
typedef struct { esp_tls_conn_state_t state; } esp_tls_t;
typedef struct { bool non_block; int timeout_ms,addr_family;const char*common_name;
    bool skip_common_name;int(*crt_bundle_attach)(void*); } esp_tls_cfg_t;
#define ESP_OK 0
#define ESP_TLS_AF_INET 1
#define ESP_TLS_ERR_SSL_WANT_READ -2
#define ESP_TLS_ERR_SSL_WANT_WRITE -3
static int esp_crt_bundle_attach(void *p){ (void)p;return ESP_OK; }
static void esp_fill_random(void *p,size_t n){ memset(p,1,n); }
static esp_tls_t fake_tls;
static const char *response;
static char bytes[513];
static size_t read_pos,write_pos;
static unsigned connects, closes;
static esp_tls_t *esp_tls_init(void) { fake_tls.state=ESP_TLS_CONNECTING;return &fake_tls; }
static int esp_tls_conn_new_async(const char* ip,int n,int port,const esp_tls_cfg_t* c,esp_tls_t*t){
    assert(strcmp(ip,"192.0.2.1")==0 && n==9 && port==443);
    assert(c->non_block && c->timeout_ms>0 && c->timeout_ms<=1500 && c->addr_family==ESP_TLS_AF_INET);
    assert(strcmp(c->common_name,"lab.example")==0 && !c->skip_common_name && c->crt_bundle_attach);
    ++connects;
    if (bad_cert) return -1;
    if (slow_tcp) return 0;
    t->state=ESP_TLS_HANDSHAKE;
    return 1;
}
static int esp_tls_get_conn_state(esp_tls_t*t,esp_tls_conn_state_t*s){ *s=t->state;return ESP_OK; }
static ssize_t esp_tls_conn_write(esp_tls_t*t,const void*p,size_t n){
    (void)t;n=n<7?n:7;assert(write_pos+n<sizeof bytes);memcpy(bytes+write_pos,p,n);write_pos+=n;
    if (dropped_route) room_cloud_idf_link(false,true);
    return (ssize_t)n;
}
static ssize_t esp_tls_conn_read(esp_tls_t*t,void*p,size_t n){
    (void)t;const size_t rem=strlen(response)-read_pos;n=n<5?n:5;n=n<rem?n:rem;
    memcpy(p,response+read_pos,n);read_pos+=n;return (ssize_t)n;
}
static int esp_tls_conn_destroy(esp_tls_t*t){ (void)t;++closes;return 0; }
"""
checks=r"""
static room_cloud_result transfer(const char *r) {
    response=r;read_pos=write_pos=0;memset(bytes,0,sizeof bytes);
    return post((lease){ctl.generation,ctl.route_epoch},"{}",2);
}
int main(void) {
    const char *url="https://lab.example/room/v1/telemetry";
    char token[65];
    memset(token,'b',sizeof token-1);token[64]=0;
    assert(!room_cloud_idf_enable(true));
    assert(!room_cloud_idf_configure("http://lab.example/room/v1/telemetry",token));
    assert(!room_cloud_idf_configure("https://x@lab.example/room/v1/telemetry",token));
    assert(!room_cloud_idf_configure("https://lab.example/room/v1/telemetry?x=1",token));
    assert(!room_cloud_idf_configure("https://-lab.example/room/v1/telemetry",token));
    assert(!room_cloud_idf_configure(url,"short"));
    assert(room_cloud_idf_configure(url,token));
    fail_task=true; assert(!room_cloud_idf_start()); assert(!room_cloud_idf_enable(true));
    fail_task=false;assert(room_cloud_idf_start());
    assert(room_cloud_idf_enable(true));
    assert(transfer("HTTP/1.1 204 No Content\r\n\r\n")==ROOM_CLOUD_RETRY);
    assert(!connects);
    room_cloud_idf_link(true,true);
    assert(transfer("HTTP/1.1 204 No Content\r\nDate: test\r\n\r\n")==ROOM_CLOUD_ACK);
    assert(strstr(bytes,"POST /room/v1/telemetry HTTP/1.1\r\nHost: lab.example\r\n"));
    assert(strstr(bytes,"Content-Length: 2\r\nConnection: close\r\n\r\n{}"));
    assert(transfer("HTTP/1.1 307 Temporary Redirect\r\nLocation: https://elsewhere.invalid/\r\n\r\n")==ROOM_CLOUD_AUTH_HOLD);
    assert(transfer("HTTP/1.1 401 Unauthorized\r\n\r\n")==ROOM_CLOUD_AUTH_HOLD);
    assert(transfer("HTTP/1.1 429 Too Many Requests\r\n\r\n")==ROOM_CLOUD_RETRY);
    assert(transfer("HTTP/1.1 200 OK\r\n\r\n")==ROOM_CLOUD_RETRY);
    assert(transfer("HTTP/1.1 204 Incomplete\r\n")==ROOM_CLOUD_RETRY);
    bad_cert=true;assert(transfer("HTTP/1.1 204 No Content\r\n\r\n")==ROOM_CLOUD_RETRY && !write_pos);bad_cert=false;
    slow_tcp=true;
    unsigned old=connects;
    assert(transfer("HTTP/1.1 204 No Content\r\n\r\n")==ROOM_CLOUD_RETRY && !write_pos && connects==old+1);
    slow_tcp=false;
    dropped_route=true;
    assert(transfer("HTTP/1.1 204 No Content\r\n\r\n")==ROOM_CLOUD_RETRY && write_pos==7);
    dropped_route=false;room_cloud_idf_link(true,true);
    no_dns=true;old=connects;uint64_t since=fake_ms;
    assert(transfer("")==ROOM_CLOUD_RETRY && connects==old && fake_ms-since==12000);
    assert(transfer("")==ROOM_CLOUD_RETRY && connects==old && fake_ms-since==12000);
    resolved(NULL,NULL,NULL);
    no_dns=false;
    assert(transfer("HTTP/1.1 204 No Content\r\n\r\n")==ROOM_CLOUD_ACK);
    assert(room_cloud_idf_configure(url,token));assert(!ctl.enabled);
    room_cloud_diag d;room_cloud_idf_status(&d);assert(d.configured&&!d.enabled);
    assert(room_cloud_idf_configure(NULL,NULL));room_cloud_idf_status(&d);assert(!d.configured&&!d.enabled);
    assert(connects==closes);
    puts("ROOM_CLOUD_IDF_MOCK_PASS auth/URL/TLS hostname/partial-IO/ACK/redirect/deadline");
}
"""
code=re.sub(r'^#include "[^"]+"\n','',(root/'main/room_cloud_idf.c').read_text(),flags=re.M)
with tempfile.TemporaryDirectory() as d:
    exe=Path(d)/'cloud_mock'
    subprocess.run([os.environ.get('CC','cc'),'-std=c11','-pedantic','-Wall','-Wextra','-Werror',
        '-fsanitize=undefined','-fno-sanitize-recover=all','-Imain','-Isrc','-Iexperiments/telemetry',
        '-x','c','-','src/room_cloud_queue.c','experiments/telemetry/room_wire.c','-lm','-o',str(exe)],
        input=(stubs+code+checks).encode(),cwd=root,check=True)
    subprocess.run([str(exe)],cwd=root,timeout=5,check=True)
