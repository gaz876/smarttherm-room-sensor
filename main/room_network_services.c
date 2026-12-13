#include "room_network_services.h"
#include "room_service_config.h"
#include "room_wifi_idf.h"
#include "sdkconfig.h"
#include "esp_timer.h"
#include "esp_netif_sntp.h"
#include "lwip/inet.h"
#include <net/if.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#ifdef CONFIG_ROOM_WITH_ADMIN_HTTPS
#include "room_web.h"
#endif
#ifdef CONFIG_ROOM_WITH_CLOUD
#include "room_cloud_idf.h"
#endif
#ifdef CONFIG_ROOM_WITH_EXTERNAL_MQTT
#include "room_mqtt_client.h"
#endif
#ifdef CONFIG_ROOM_WITH_COMPAT_MQTT
#include "room_compat_idf.h"
static void prepare_compat(void) {
    char record[192];
    room_compat_policy p;
    if (room_service_text(ROOM_SECRET_COMPAT_MQTT,record,sizeof record) &&
        room_compat_parse(&p,record,strlen(record))) (void)room_compat_start(&p);
    enroll_wipe(record,sizeof record);
    enroll_wipe(&p,sizeof p);
}
#endif
static atomic_bool link_live;
static atomic_uint last_sync;
static bool clock_active;
static char clock_addr[16];
static unsigned second(void) { return (unsigned)(esp_timer_get_time()/INT64_C(1000000)); }
static bool private_v4(const char *s) {
    struct in_addr a;
    if (inet_pton(AF_INET,s,&a)!=1) return false;
    uint32_t v=ntohl(a.s_addr);
    return (v&UINT32_C(0xff000000))==UINT32_C(0x0a000000) ||
           (v&UINT32_C(0xfff00000))==UINT32_C(0xac100000) ||
           (v&UINT32_C(0xffff0000))==UINT32_C(0xc0a80000);
}
static void synced(struct timeval *tv) {
    if (atomic_load(&link_live) && tv && tv->tv_sec>=INT64_C(1735689600) && tv->tv_sec<INT64_C(4102444800))
        atomic_store(&last_sync,second()+1u);
}
bool room_network_clock_ready(void) {
    const unsigned at=atomic_load(&last_sync);
    const time_t wall=time(NULL);
    return atomic_load(&link_live) && at && second()+1u-at<=7200u &&
           wall>=INT64_C(1735689600) && wall<INT64_C(4102444800);
}
#ifdef CONFIG_ROOM_WITH_EXTERNAL_MQTT
static bool mqtt_approved;
static bool mqtt_online(void) { return room_network_clock_ready(); }
static bool mqtt_permitted(void) { return mqtt_approved; }
static void prepare_mqtt(void) {
    static room_mqtt_client_config p;
    char role[20];
    if (room_service_text(ROOM_SECRET_MQTT_ROLE,role,sizeof role) && !strcmp(role,"telemetry-v1") &&
        room_service_text(ROOM_SECRET_MQTT_URI,p.hostname,sizeof p.hostname) &&
        room_service_text(ROOM_SECRET_MQTT_CA,p.ca_pem,sizeof p.ca_pem) &&
        room_service_text(ROOM_SECRET_MQTT_USER,p.username,sizeof p.username) &&
        room_service_text(ROOM_SECRET_MQTT_PASS,p.password,sizeof p.password) &&
        room_service_text(ROOM_SECRET_MQTT_ID,p.client_id,sizeof p.client_id) &&
        room_service_text(ROOM_SECRET_CONTROLLER_ID,p.controller_id,sizeof p.controller_id)) {
        p.port=8883;
        p.telemetry_acl_confirmed=true;
        mqtt_approved=true;
        (void)room_mqtt_client_start(&p,mqtt_online,mqtt_permitted,NULL);
    }
    enroll_wipe(&p,sizeof p);enroll_wipe(role,sizeof role);
}
#endif
void room_network_services_prepare(void) {
#ifdef CONFIG_ROOM_WITH_COMPAT_MQTT
    prepare_compat();
#endif
    if (!room_service_text(ROOM_SECRET_TIME_SERVER,clock_addr,sizeof clock_addr) || !private_v4(clock_addr))
        enroll_wipe(clock_addr,sizeof clock_addr);
#ifdef CONFIG_ROOM_WITH_ADMIN_HTTPS
    (void)room_web_configure();
#endif
#ifdef CONFIG_ROOM_WITH_EXTERNAL_MQTT
    prepare_mqtt();
#endif
#ifdef CONFIG_ROOM_WITH_CLOUD
    char url[128],secret[65];
    if (room_service_text(ROOM_SECRET_CLOUD_URL,url,sizeof url) &&
        room_service_text(ROOM_SECRET_CLOUD_TOKEN,secret,sizeof secret) &&
        room_cloud_idf_start()) (void)room_cloud_idf_configure(url,secret);
    enroll_wipe(url,sizeof url);enroll_wipe(secret,sizeof secret);
#endif
}
void room_network_services_step(bool sta) {
    char name[IFNAMSIZ]={0};
#ifdef CONFIG_ROOM_WITH_COMPAT_MQTT
    uint8_t ip[4]={0},mac[6]={0};
    const bool live=sta && room_wifi_idf_sta_binding(name,sizeof name,ip,mac);
    room_compat_link(live?name:NULL,ip,mac);
#else
    const bool live=sta && room_wifi_idf_sta_name(name,sizeof name);
#endif
    const bool previous=atomic_exchange(&link_live,live);
    if (!live && previous) {
        atomic_store(&last_sync,0);
        if (clock_active) {esp_netif_sntp_deinit();clock_active=false;}
    } else if (live && !previous && *clock_addr) {
        /* Only the explicitly commissioned private LAN timeserver; no
         * broadcast, DHCP supplied server, or Internet fallback in firmware.
         * SNTP itself is NOT cryptographically authenticated. */
        const esp_sntp_config_t config={
            .smooth_sync=false,.server_from_dhcp=false,.wait_for_sync=false,.start=true,
            .sync_cb=synced,.renew_servers_after_new_IP=false,.num_of_servers=1,.servers={clock_addr}
        };
        clock_active=esp_netif_sntp_init(&config)==ESP_OK;
    }
#ifdef CONFIG_ROOM_WITH_ADMIN_HTTPS
    room_web_sta(live?name:NULL);
#endif
#ifdef CONFIG_ROOM_WITH_CLOUD
    room_cloud_idf_link(live,room_network_clock_ready());
#if defined(CONFIG_ROOM_WITH_EXTERNAL_MQTT) || defined(CONFIG_ROOM_WITH_COMPAT_MQTT)
    int32_t values[ROOM_BOILER_COUNT]={0};
    const uint64_t now=(uint64_t)(esp_timer_get_time()/1000);
    uint32_t mask=0;
#ifdef CONFIG_ROOM_WITH_COMPAT_MQTT
    if (room_compat_configured()) mask=room_compat_boiler(now,65000,values);
#ifdef CONFIG_ROOM_WITH_EXTERNAL_MQTT
    else
#endif
#endif
#ifdef CONFIG_ROOM_WITH_EXTERNAL_MQTT
    mask=room_mqtt_client_boiler_snapshot(now,65000,values);
#endif
    if (!live) mask=0;
    (void)room_cloud_idf_boiler(mask,values,mask?now+120u:0);
#endif
#endif
}
