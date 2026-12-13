/* Synthetic ESP32-C3 QEMU only. No ordinary firmware, hardware or deployment. */
#include "sdkconfig.h"
#if !defined(ROOM_COMPAT_QEMU_TLS_ONLY) || !ROOM_COMPAT_QEMU_TLS_ONLY
#error "This isolated TLS fixture must never be in a device image"
#endif
#if !defined(CONFIG_MBEDTLS_TLS_SERVER) || !defined(CONFIG_LWIP_NETIF_LOOPBACK)
#error "QEMU TLS needs the native TLS server and lwIP 127.0.0.1 loopback"
#endif
#include "room_compat_qemu_tls_pem.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_tls.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>

#define HOST "room-qemu.invalid"
#define IO_MS 5000
#define ROUNDS 2u
#define ATTEMPTS (1u+2u*ROUNDS)
static const char TAG[]="qemu_tls";
static const char get_status[]="GET /api/status HTTP/1.1\r\nHost: " HOST "\r\nConnection: close\r\n\r\n";
static const char post_cloud[]="POST /room/v1/telemetry HTTP/1.1\r\nHost: " HOST
    "\r\nContent-Type: application/json\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}";
static const char status_ok[]="HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
    "Content-Length: 18\r\nConnection: close\r\n\r\n{\"synthetic\":true}";
static const char cloud_ok[]="HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
static bool started; /* caller must be the one QEMU startup owner */
extern bool room_compat_qemu_ota_active(void);
static void observe(bool *overlap) { if (overlap && room_compat_qemu_ota_active()) *overlap=true; }

static bool tls_retry(ssize_t n) {
    return n==ESP_TLS_ERR_SSL_WANT_READ || n==ESP_TLS_ERR_SSL_WANT_WRITE;
}
static bool send_text(esp_tls_t *t,const char *s,bool *overlap) {
    size_t left=strlen(s);
    const int64_t end=esp_timer_get_time()+(int64_t)IO_MS*1000;
    while (left && esp_timer_get_time()<end) {
        observe(overlap);
        const ssize_t n=esp_tls_conn_write(t,s,left);
        observe(overlap);
        if (n>0 && (size_t)n<=left) { left-=(size_t)n; s+=n; }
        else if (tls_retry(n)) vTaskDelay(1);
        else return false;
    }
    return !left;
}
static bool read_text(esp_tls_t *t,const char *expected,bool *overlap) {
    char small[32];
    size_t left=strlen(expected);
    const int64_t end=esp_timer_get_time()+(int64_t)IO_MS*1000;
    while (left && esp_timer_get_time()<end) {
        const size_t want=left<sizeof small?left:sizeof small;
        observe(overlap);
        const ssize_t n=esp_tls_conn_read(t,small,want);
        observe(overlap);
        if (tls_retry(n)) { vTaskDelay(1); continue; }
        if (n<=0 || (size_t)n>want || memcmp(small,expected,(size_t)n)!=0) return false;
        left-=(size_t)n; expected+=n;
    }
    return !left;
}
static bool one_server(int fd,unsigned i) {
    /* Socket remains our responsibility; pinned IDF server_session_delete
     * frees session resources, not the accepted socket. */
    const struct timeval timeout={.tv_sec=IO_MS/1000};
    if (setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout)!=0 ||
        setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof timeout)!=0) return false;
    esp_tls_t *t=esp_tls_init();
    if (!t) return false;
    esp_tls_cfg_server_t cfg={
        .servercert_buf=room_compat_qemu_tls_cert_pem,
        .servercert_bytes=sizeof room_compat_qemu_tls_cert_pem,
        .serverkey_buf=room_compat_qemu_tls_key_pem,
        .serverkey_bytes=sizeof room_compat_qemu_tls_key_pem,
        .cacert_buf=room_compat_qemu_tls_ca_pem,
        .cacert_bytes=sizeof room_compat_qemu_tls_ca_pem,
        .tls_handshake_timeout_ms=IO_MS,.tls_version=ESP_TLS_VER_TLS_1_2
    };
    const int handshake=esp_tls_server_session_create(&cfg,fd,t);
    const bool ok=i==0 ? handshake!=0 :
        handshake==0 && read_text(t,i%2?get_status:post_cloud,NULL) &&
        send_text(t,i%2?status_ok:cloud_ok,NULL);
    esp_tls_server_session_delete(t);
    return ok;
}
static void server(void *arg) {
    const int listen_fd=(int)(intptr_t)arg;
    bool ok=true;
    for (unsigned i=0;i<ATTEMPTS && ok;i++) {
        struct timeval wait={.tv_sec=IO_MS/1000};
        fd_set read_set;
        FD_ZERO(&read_set);FD_SET(listen_fd,&read_set);
        if (select(listen_fd+1,&read_set,NULL,NULL,&wait)!=1) {ok=false;break;}
        struct sockaddr_in peer={0}; socklen_t len=sizeof peer;
        const int fd=accept(listen_fd,(struct sockaddr *)&peer,&len);
        if (fd<0) {ok=false;break;}
        ok=peer.sin_family==AF_INET && peer.sin_addr.s_addr==htonl(INADDR_LOOPBACK) && one_server(fd,i);
        (void)close(fd);
        if (!ok) ESP_LOGE(TAG,"ROOM_QEMU_TLS_FAIL server exchange %u",i);
    }
    (void)close(listen_fd);
    if (ok) ESP_LOGI(TAG,"ROOM_QEMU_TLS_SERVER_PASS (synthetic mTLS; no runtime listener)");
    else ESP_LOGE(TAG,"ROOM_QEMU_TLS_FAIL server completed no workload");
    vTaskDelete(NULL);
}
static bool one_client(int port,unsigned i,bool *out_overlap) {
    esp_tls_t *t=esp_tls_init();
    if (!t) return false;
    esp_tls_cfg_t c={
        .cacert_buf=room_compat_qemu_tls_ca_pem,.cacert_bytes=sizeof room_compat_qemu_tls_ca_pem,
        .common_name=HOST,.skip_common_name=false,.addr_family=ESP_TLS_AF_INET,
        .timeout_ms=IO_MS,.tls_version=ESP_TLS_VER_TLS_1_2
    };
    if (i!=0) {
        c.clientcert_buf=room_compat_qemu_tls_client_cert_pem;
        c.clientcert_bytes=sizeof room_compat_qemu_tls_client_cert_pem;
        c.clientkey_buf=room_compat_qemu_tls_client_key_pem;
        c.clientkey_bytes=sizeof room_compat_qemu_tls_client_key_pem;
    }
    bool overlap=false;
    observe(&overlap);
    const int handshake=esp_tls_conn_new_sync("127.0.0.1",9,port,&c,t);
    observe(&overlap);
    const bool ok=i==0 ? handshake<0 :
        handshake==1 && send_text(t,i%2?get_status:post_cloud,&overlap) &&
        read_text(t,i%2?status_ok:cloud_ok,&overlap);
    if (i && ok && overlap) *out_overlap=true;
    (void)esp_tls_conn_destroy(t);
    return ok;
}
static void run(void *unused) {
    (void)unused;
    int fd=-1;
    const esp_err_t initialized=esp_netif_init();
    if (initialized!=ESP_OK && initialized!=ESP_ERR_INVALID_STATE) goto fail;
#if defined(CONFIG_MBEDTLS_HAVE_TIME_DATE)
    const struct timeval test_clock={.tv_sec=(time_t)ROOM_COMPAT_EPOCH};
    if (settimeofday(&test_clock,NULL)!=0) goto fail;
#endif
    fd=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    if (fd<0 || fd>=FD_SETSIZE) goto fail;
    struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=0,.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    socklen_t len=sizeof addr;
    if (bind(fd,(struct sockaddr *)&addr,sizeof addr)!=0 ||
        getsockname(fd,(struct sockaddr *)&addr,&len)!=0 || !addr.sin_port ||
        addr.sin_addr.s_addr!=htonl(INADDR_LOOPBACK) || listen(fd,1)!=0) goto fail;
    if (xTaskCreate(server,"qemu_tls_srv",8192,(void *)(intptr_t)fd,3,NULL)!=pdPASS) goto fail;
    fd=-1; /* only the server now owns it */
    bool overlap=false;
    ESP_LOGI(TAG,"ROOM_QEMU_TLS_READY private synthetic loopback");
    for (unsigned i=0;i<ATTEMPTS;i++) {
        if (!one_client((int)ntohs(addr.sin_port),i,&overlap)) {
            ESP_LOGE(TAG,"ROOM_QEMU_TLS_FAIL client exchange %u",i); goto fail;
        }
        vTaskDelay(1);
    }
    ESP_LOGI(TAG,"ROOM_QEMU_TLS_PASS overlap=%u (synthetic mTLS, unauthorized client rejected, HTTP 200/204)",overlap?1u:0u);
    vTaskDelete(NULL);
    return;
fail:
    if (fd>=0) (void)close(fd);
    ESP_LOGE(TAG,"ROOM_QEMU_TLS_FAIL client workload unavailable");
    vTaskDelete(NULL);
}
bool room_compat_qemu_tls_start(void) {
    if (started) return false;
    started=xTaskCreate(run,"qemu_tls_cli",8192,NULL,3,NULL)==pdPASS;
    if (!started) ESP_LOGE(TAG,"ROOM_QEMU_TLS_FAIL client task allocation");
    return started;
}
