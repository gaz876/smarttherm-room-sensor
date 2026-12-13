#include "room_web.h"
#include "room_web_ui.h"
#include "room_network_services.h"
#include "room_admin_policy.h"
#include "room_service_config.h"
#include "room_runtime.h"
#include "sdkconfig.h"
#ifdef CONFIG_ROOM_WITH_CLOUD
#include "room_cloud_idf.h"
#endif
#ifdef CONFIG_ROOM_WITH_LOCAL_OTA
#include "room_ota.h"
#endif
#include "esp_heap_caps.h"
#include "esp_https_server.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <inttypes.h>
#include <math.h>
#include <net/if.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static struct {
    uint8_t cert[2048], key[2048], ca[2048];
    size_t cert_len,key_len,ca_len;
    char origin[262], wanted[IFNAMSIZ];
    atomic_bool admit;
    struct ifreq bound;
    TaskHandle_t task;
    bool attempted;
} web;
static portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
static bool header(httpd_req_t *r,const char *name,char *value,size_t cap) {
    size_t n=httpd_req_get_hdr_value_len(r,name);
    return n && n<cap && httpd_req_get_hdr_value_str(r,name,value,cap)==ESP_OK;
}
static bool allow(httpd_req_t *r,bool post) {
    if (!r || !atomic_load(&web.admit) || strchr(r->uri,'?')) return false;
    char host[254];
    if (!header(r,"Host",host,sizeof host)) return false;
    if (!post) return room_admin_host(web.origin,host);
    char origin[262],proof[4];
    return header(r,"Origin",origin,sizeof origin) &&
        header(r,"X-Room-CSRF",proof,sizeof proof) &&
        !httpd_req_get_hdr_value_len(r,"Transfer-Encoding") &&
        !httpd_req_get_hdr_value_len(r,"Content-Encoding") &&
        room_admin_post(web.origin,host,origin,proof);
}
static bool media(httpd_req_t *r,const char *expect) {
    char text[48];
    return header(r,"Content-Type",text,sizeof text)&&!strcmp(text,expect);
}
static bool reply_headers(httpd_req_t *r,const char *type) {
    return httpd_resp_set_type(r,type)==ESP_OK &&
        httpd_resp_set_hdr(r,"Cache-Control","no-store")==ESP_OK &&
        httpd_resp_set_hdr(r,"X-Content-Type-Options","nosniff")==ESP_OK &&
        httpd_resp_set_hdr(r,"Content-Security-Policy",
          "default-src 'none'; script-src 'self'; connect-src 'self'; style-src 'unsafe-inline'; frame-ancestors 'none'; base-uri 'none'; form-action 'self'")==ESP_OK;
}
static esp_err_t send_text(httpd_req_t *r,const char *s) {
    if (!reply_headers(r,"text/plain; charset=utf-8")) return ESP_FAIL;
    return httpd_resp_sendstr(r,s);
}
static esp_err_t error(httpd_req_t *r,httpd_err_code_t code) {
    (void)httpd_resp_send_err(r,code,"Request refused");
    /* Close; do not keep parsing rejected or partially read input. */
    return ESP_FAIL;
}
static esp_err_t root(httpd_req_t *r) {
    if (!allow(r,false)) return error(r,HTTPD_403_FORBIDDEN);
    if (!reply_headers(r,"text/html; charset=utf-8")) return ESP_FAIL;
    return httpd_resp_send(r,room_web_html,sizeof(room_web_html)-1);
}
static esp_err_t panel(httpd_req_t *r) {
    if (!allow(r,false)) return error(r,HTTPD_403_FORBIDDEN);
    if (!reply_headers(r,"application/javascript; charset=utf-8")) return ESP_FAIL;
    return httpd_resp_send(r,room_web_js,sizeof(room_web_js)-1);
}
static bool ota_present(void) {
#if defined(CONFIG_ROOM_WITH_LOCAL_OTA) && defined(CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE) && defined(CONFIG_SECURE_SIGNED_ON_UPDATE) && !defined(CONFIG_BOOTLOADER_APP_ANTI_ROLLBACK)
    return true;
#else
    return false;
#endif
}
static esp_err_t diag(httpd_req_t *r) {
    if (!allow(r,false)) return error(r,HTTPD_403_FORBIDDEN);
    sht40_sample s={0};
    room_settings_result ms;
    room_settings a={0};
    const bool good=room_runtime_snapshot(&s,&ms)==ROOM_OK && s.valid &&
        isfinite(s.temperature) && s.temperature>=-55 && s.temperature<=140 &&
        isfinite(s.humidity) && s.humidity>=0 && s.humidity<=100;
    const bool settings=room_runtime_settings(&a,&ms);
    char temp[16]="null",rh[16]="null",out[384];
    if (good) {
        (void)snprintf(temp,sizeof temp,"%ld",lround(s.temperature*1000));
        (void)snprintf(rh,sizeof rh,"%ld",lround(s.humidity*1000));
    }
    bool supported=false,on=false;
    unsigned pending=0;
    uint32_t dropped=0;
#ifdef CONFIG_ROOM_WITH_CLOUD
    room_cloud_diag cloud={0};
    room_cloud_idf_status(&cloud);
    supported=cloud.configured;
    on=cloud.enabled;pending=cloud.pending;dropped=cloud.dropped;
#endif
    const uint32_t caps=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
    const int n=snprintf(out,sizeof out,
        "{\"temp\":%s,\"rh\":%s,\"heap\":%zu,\"min_heap\":%zu,\"uptime_s\":%" PRIi64
        ",\"interval_s\":%" PRIu32 ",\"correction\":%" PRIi32
        ",\"cloud_supported\":%s,\"cloud_on\":%s,\"pending\":%u,\"dropped\":%" PRIu32
        ",\"ota_supported\":%s}",temp,rh,heap_caps_get_free_size(caps),
        heap_caps_get_minimum_free_size(caps),esp_timer_get_time()/INT64_C(1000000),
        settings?a.interval_ms/1000u:0u,settings?a.correction_mdeg:0,
        supported?"true":"false",on?"true":"false",pending,dropped,ota_present()?"true":"false");
    if (n<0 || (size_t)n>=sizeof out || !reply_headers(r,"application/json")) return ESP_FAIL;
    return httpd_resp_send(r,out,n);
}
static bool read_short(httpd_req_t *r,char *buf,size_t cap) {
    size_t off=0;
    int64_t start=esp_timer_get_time();
    if (!r->content_len || r->content_len>=cap || !media(r,"text/plain")) return false;
    while (off<r->content_len) {
        const int64_t t=esp_timer_get_time();
        if (t<start || t-start>=2000000 || !atomic_load(&web.admit)) return false;
        int n=httpd_req_recv(r,buf+off,r->content_len-off);
        if (n<=0 || (size_t)n>r->content_len-off) return false;
        off+=(size_t)n;
    }
    buf[off]='\0';
    int64_t t=esp_timer_get_time();
    return t>=start && t-start<2000000 && atomic_load(&web.admit);
}
static esp_err_t settings(httpd_req_t *r) {
    if (!allow(r,true)) return error(r,HTTPD_403_FORBIDDEN);
    char body[24];
    room_settings a;
    uint32_t ticket;
    if (!read_short(r,body,sizeof body) || !room_admin_settings(body,r->content_len,&a))
        return error(r,HTTPD_400_BAD_REQUEST);
    if (!room_runtime_request_settings(a,false,&ticket)) return error(r,HTTPD_500_INTERNAL_SERVER_ERROR);
    return send_text(r,"Запрос принят. Проверьте сохранённые значения в диагностике.");
}
static esp_err_t cloud(httpd_req_t *r) {
    if (!allow(r,true)) return error(r,HTTPD_403_FORBIDDEN);
#ifdef CONFIG_ROOM_WITH_CLOUD
    char body[3];
    if (!read_short(r,body,sizeof body) || r->content_len!=1 || (body[0]!='0'&&body[0]!='1'))
        return error(r,HTTPD_400_BAD_REQUEST);
    if (!room_cloud_idf_enable(body[0]=='1')) return error(r,HTTPD_500_INTERNAL_SERVER_ERROR);
    return send_text(r,body[0]=='1'?"Телеметрия разрешена.":"Телеметрия отключена.");
#else
    return error(r,HTTPD_500_INTERNAL_SERVER_ERROR);
#endif
}
#ifdef CONFIG_ROOM_WITH_LOCAL_OTA
typedef struct { httpd_req_t *req; room_ota_op operation; } ota_context;
static bool ota_auth(void *ctx,room_ota_op op) {
    ota_context *x=ctx;
    /* Headers are checked before reading the body; HTTPD can release them
     * later. This context is bound to the single, mutually-authenticated
     * HTTPS request for the entire call. Revocation is checked at each chunk. */
    return op==x->operation && atomic_load(&web.admit);
}
static ssize_t ota_read(void *ctx,uint8_t *p,size_t n) {
    return httpd_req_recv(((ota_context *)ctx)->req,(char *)p,n);
}
static esp_err_t upload(httpd_req_t *r) {
    if (!ota_present() || !allow(r,true)) return error(r,HTTPD_403_FORBIDDEN);
    if (!media(r,"application/octet-stream")) return error(r,HTTPD_400_BAD_REQUEST);
    room_ota_receipt receipt;
    ota_context x={r,ROOM_OTA_UPLOAD};
    if (room_ota_upload(r->content_len,ota_read,ota_auth,&x,&receipt)!=ESP_OK)
        return error(r,HTTPD_400_BAD_REQUEST);
    char out[81];
    static const char hex[]="0123456789abcdef";
    for (unsigned i=0;i<32;i++) {
        out[2*i]=hex[receipt.digest[i]>>4];out[2*i+1]=hex[receipt.digest[i]&15u];
    }
    (void)snprintf(out+64,sizeof(out)-64,"\n%zu",receipt.length);
    return send_text(r,out);
}
static unsigned nibble(char c) {
    if (c>='0'&&c<='9') return (unsigned)(c-'0');
    if (c>='a'&&c<='f') return (unsigned)(c-'a'+10);
    return 256;
}
static esp_err_t select_ota(httpd_req_t *r) {
    if (!ota_present() || !allow(r,true)) return error(r,HTTPD_403_FORBIDDEN);
    char raw[81];
    if (!read_short(r,raw,sizeof raw) || r->content_len<66 || r->content_len>72 || raw[64]!='\n')
        return error(r,HTTPD_400_BAD_REQUEST);
    room_ota_receipt receipt={0};
    for (unsigned i=0;i<32;i++) {
        unsigned a=nibble(raw[2*i]),b=nibble(raw[2*i+1]);
        if (a>15 || b>15) return error(r,HTTPD_400_BAD_REQUEST);
        receipt.digest[i]=(uint8_t)(a*16u+b);
    }
    for (size_t i=65;i<r->content_len;i++) {
        if (raw[i]<'0' || raw[i]>'9') return error(r,HTTPD_400_BAD_REQUEST);
        receipt.length=receipt.length*10u+(unsigned)(raw[i]-'0');
    }
    ota_context x={r,ROOM_OTA_SELECT_BOOT};
    if (!receipt.length || room_ota_select_boot(&receipt,ota_auth,&x)!=ESP_OK)
        return error(r,HTTPD_400_BAD_REQUEST);
    return send_text(r,"Выбран образ для следующего запуска. Перезагрузка не выполнена.");
}
static esp_err_t accept_ota(httpd_req_t *r) {
    if (!ota_present() || !allow(r,true)) return error(r,HTTPD_403_FORBIDDEN);
    char body[3];ota_context x={r,ROOM_OTA_ACCEPT_TRIAL};
    if (!read_short(r,body,sizeof body) || r->content_len!=1 || body[0]!='1' ||
        room_ota_confirm_trial(ota_auth,&x)!=ESP_OK) return error(r,HTTPD_400_BAD_REQUEST);
    return send_text(r,"Пробный запуск подтверждён.");
}
static esp_err_t reject_ota(httpd_req_t *r) {
    if (!ota_present() || !allow(r,true)) return error(r,HTTPD_403_FORBIDDEN);
    char body[3];ota_context x={r,ROOM_OTA_REJECT_TRIAL};
    if (!read_short(r,body,sizeof body) || r->content_len!=1 || body[0]!='1' ||
        room_ota_reject_trial(ota_auth,&x)!=ESP_OK) return error(r,HTTPD_400_BAD_REQUEST);
    return send_text(r,"Откат выбран. Перезагрузка не выполнена.");
}
#endif
static bool register_routes(httpd_handle_t h) {
    const httpd_uri_t u[]={
        {.uri="/",.method=HTTP_GET,.handler=root},
        {.uri="/panel.js",.method=HTTP_GET,.handler=panel},
        {.uri="/api/status",.method=HTTP_GET,.handler=diag},
        {.uri="/api/settings",.method=HTTP_POST,.handler=settings},
        {.uri="/api/cloud",.method=HTTP_POST,.handler=cloud},
#ifdef CONFIG_ROOM_WITH_LOCAL_OTA
        {.uri="/api/ota/upload",.method=HTTP_POST,.handler=upload},
        {.uri="/api/ota/select",.method=HTTP_POST,.handler=select_ota},
        {.uri="/api/ota/accept",.method=HTTP_POST,.handler=accept_ota},
        {.uri="/api/ota/reject",.method=HTTP_POST,.handler=reject_ota},
#endif
    };
    for (size_t i=0;i<sizeof u/sizeof *u;i++) if (httpd_register_uri_handler(h,&u[i])!=ESP_OK) return false;
    return true;
}
static void manage(void *unused) {
    (void)unused;
    httpd_handle_t server=NULL;
    for (;;) {
        char name[IFNAMSIZ];
        portENTER_CRITICAL(&mux);memcpy(name,web.wanted,sizeof name);portEXIT_CRITICAL(&mux);
        /* Time must be configured by a trusted device commissioning source.
         * TLS date verification is also mandatory at build time. */
        const bool ready=*name && room_network_clock_ready();
        if (server && (!ready || strcmp(name,web.bound.ifr_name))) {
            atomic_store(&web.admit,false);
            if (httpd_ssl_stop(server)!=ESP_OK) {vTaskDelete(NULL);return;}
            server=NULL;
        }
        if (!server && ready) {
            httpd_ssl_config_t cfg=HTTPD_SSL_CONFIG_DEFAULT();
            memcpy(web.bound.ifr_name,name,sizeof name);
            cfg.httpd.if_name=&web.bound;
            cfg.httpd.max_open_sockets=2;cfg.httpd.max_uri_handlers=9;
            cfg.httpd.recv_wait_timeout=1;cfg.httpd.send_wait_timeout=1;
            cfg.httpd.lru_purge_enable=false;
            /* Native signature verification must not run on the small
             * measurement stack. Size admission measured in QEMU fixture;
             * real TLS/OTA coincident stack high-water still required. */
            cfg.httpd.stack_size=ota_present()?16384u:8192u;
            cfg.tls_handshake_timeout_ms=3000;
            cfg.servercert=web.cert;cfg.servercert_len=web.cert_len;
            cfg.prvtkey_pem=web.key;cfg.prvtkey_len=web.key_len;
            cfg.cacert_pem=web.ca;cfg.cacert_len=web.ca_len; /* client CA mandatory */
            if (httpd_ssl_start(&server,&cfg)!=ESP_OK || !server || !register_routes(server)) {
                if (server) (void)httpd_ssl_stop(server);
                vTaskDelete(NULL);return; /* no retry on ambiguous failure */
            }
        }
        if (server && ready) {
            portENTER_CRITICAL(&mux);
            atomic_store(&web.admit,!strcmp(web.wanted,web.bound.ifr_name)&&*web.wanted);
            portEXIT_CRITICAL(&mux);
        }
        vTaskDelay(pdMS_TO_TICKS(350));
    }
}
bool room_web_configure(void) {
#ifndef CONFIG_MBEDTLS_HAVE_TIME_DATE
    return false;
#else
    if (web.attempted) return false;
    web.attempted=true;
    if (room_secure_service_read(ROOM_SECRET_WEB_CERT,web.cert,sizeof web.cert,&web.cert_len) &&
        room_secure_service_read(ROOM_SECRET_WEB_KEY,web.key,sizeof web.key,&web.key_len) &&
        room_secure_service_read(ROOM_SECRET_WEB_CA,web.ca,sizeof web.ca,&web.ca_len) &&
        room_service_text(ROOM_SECRET_WEB_ORIGIN,web.origin,sizeof web.origin) &&
        room_admin_origin(web.origin) &&
        xTaskCreate(manage,"room_web_mgr",4096,NULL,3,&web.task)==pdPASS) return true;
    enroll_wipe(web.cert,sizeof web.cert);enroll_wipe(web.key,sizeof web.key);enroll_wipe(web.ca,sizeof web.ca);
    return false;
#endif
}
void room_web_sta(const char *name) {
    if (!web.task) return;
    portENTER_CRITICAL(&mux);
    if (!name || !*name || strcmp(web.wanted,name)) atomic_store(&web.admit,false);
    memset(web.wanted,0,sizeof web.wanted);
    if (name) (void)strncpy(web.wanted,name,sizeof web.wanted-1);
    portEXIT_CRITICAL(&mux);
}
