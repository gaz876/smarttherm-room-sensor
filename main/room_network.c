#include "room_network.h"
#include "room_network_owner.h"
#include "sdkconfig.h"
#ifdef CONFIG_ROOM_WITH_USB_COMMISSION
#include "room_usb_commission.h"
#endif
#ifdef CONFIG_ROOM_WITH_AP_SETUP
#include "room_http_idf_peer.h"
#endif
#if defined(CONFIG_ROOM_WITH_ADMIN_HTTPS) || defined(CONFIG_ROOM_WITH_EXTERNAL_MQTT) || defined(CONFIG_ROOM_WITH_CLOUD) || defined(CONFIG_ROOM_WITH_COMPAT_MQTT)
#define ROOM_NETWORK_SERVICES 1
#include "room_network_services.h"
#endif
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#if defined(CONFIG_NVS_ENCRYPTION) || defined(CONFIG_SECURE_FLASH_ENC_ENABLED) || defined(CONFIG_SECURE_BOOT)
#error "This experimental build must not enable automatic security provisioning"
#endif
static bool launched;
static unsigned selected_key;
static void network_task(void *arg) {
    (void)arg;
#ifdef CONFIG_ROOM_WITH_USB_COMMISSION
    room_usb_commission_run(selected_key);
    vTaskDelete(NULL);
    return;
#endif
    room_secure_status status;
#ifdef CONFIG_ROOM_WITH_AP_SETUP
    static room_http_backend backend;
    static room_http_idf_driver driver_state;
    static room_http_idf_peer peer;
    room_http_driver driver;
    peer=room_http_idf_peer_local();
    const bool driver_ok=room_http_idf_driver_init(&driver_state,&peer,room_http_idf_peer_observe,&driver);
    bool station=driver_ok?room_http_backend_prepare_owner(&backend,driver,selected_key,&status):
                              room_network_owner_prepare(selected_key,NULL,&status);
#else
    bool station=room_network_owner_prepare(selected_key,NULL,&status);
#endif
    ESP_LOGI("room_network","Storage status=%d; station initialized=%d",(int)status,(int)station);
    /* Missing/corrupt profile is not authorization to open an AP. */
    if (!station) { vTaskDelete(NULL); return; }
#ifdef ROOM_NETWORK_SERVICES
    room_network_services_prepare();
#endif
    TickType_t ticks=pdMS_TO_TICKS(50);
    for (;;) {
#ifdef ROOM_NETWORK_SERVICES
        const bool online=room_wifi_idf_step(NULL);
        room_network_services_step(online);
#else
        (void)room_wifi_idf_step(NULL);
#endif
        vTaskDelay(ticks?ticks:1);
    }
}
bool room_network_start(int key_id) {
    if (key_id<0) return key_id==-1;
    if (key_id>=6 || launched) return false;
    selected_key=(unsigned)key_id;
    launched=true;
    if (xTaskCreate(network_task,"room_net",6144,NULL,4,NULL)!=pdPASS) {
        launched=false;
        return false;
    }
    return true;
}
