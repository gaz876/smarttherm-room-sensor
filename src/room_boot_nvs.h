#ifndef ROOM_BOOT_NVS_H
#define ROOM_BOOT_NVS_H
#include "room_mqtt_boot_lease.h"
#include "nvs.h"
/* Dedicated namespace/key, no erase or automatic provisioning. NVS must be
 * initialized and exclusively owned by the caller. No default startup hook. */
static inline bool room_boot_nvs_read(void *ctx,uint8_t *p,size_t *n){
    (void)ctx;nvs_handle_t h;
    if(nvs_open("room_boot",NVS_READONLY,&h)!=ESP_OK)return false;
    esp_err_t e=nvs_get_blob(h,"epoch",p,n);nvs_close(h);return e==ESP_OK;
}
static inline bool room_boot_nvs_commit(void *ctx,const uint8_t *p,size_t n){
    (void)ctx;nvs_handle_t h;
    if(nvs_open("room_boot",NVS_READWRITE,&h)!=ESP_OK)return false;
    esp_err_t e=nvs_set_blob(h,"epoch",p,n);if(e==ESP_OK)e=nvs_commit(h);
    nvs_close(h);return e==ESP_OK;
}
static inline room_boot_store room_boot_nvs_store(void){
    return (room_boot_store){NULL,room_boot_nvs_read,room_boot_nvs_commit};
}
#endif
