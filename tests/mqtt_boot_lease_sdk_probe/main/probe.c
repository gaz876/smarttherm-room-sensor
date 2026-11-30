/* Isolated QEMU fixture. Explicit zero provisioning is allowed ONLY in its
 * disposable NVS image, never in actual firmware. No network or hardware. */
#include "room_boot_nvs.h"
#include "nvs_flash.h"
#include "esp_system.h"
#include <assert.h>
#include <stdio.h>
#ifdef NDEBUG
#error Assertions required
#endif
void app_main(void){
    assert(nvs_flash_init()==ESP_OK);
    room_boot_store store=room_boot_nvs_store();
    uint8_t record[ROOM_BOOT_RECORD_SIZE];size_t n=sizeof record;
    nvs_handle_t h;assert(nvs_open("room_boot",NVS_READWRITE,&h)==ESP_OK);
    esp_err_t err=nvs_get_blob(h,"epoch",record,&n);nvs_close(h);
    uint64_t epoch=UINT64_MAX;
    if(err==ESP_ERR_NVS_NOT_FOUND){
        assert(!room_boot_reserve(&store,&epoch)&&epoch==0);
        room_boot_record(0,record);assert(store.commit(store.ctx,record,sizeof record));
        puts("MQTT_BOOT_MISSING_DENIED");fflush(stdout);
    }else assert(err==ESP_OK&&n==sizeof record);
    assert(room_boot_reserve(&store,&epoch));assert(epoch>=1&&epoch<=3);
    room_receiver_lease r;room_lease_link live;room_lease_request q;
    assert(room_lease_init(&r,epoch,100,0));assert(room_lease_bind(&r,1,0,&live));
    assert(room_lease_issue(&r,0,10,&q));
    if(epoch>1){
        room_lease_sample old={{{epoch-1,1,1},1},1};
        assert(!room_lease_accept(&r,1,live,old));assert(!room_lease_usable(&r,1,live));
        printf("MQTT_BOOT_OLD_RESPONSE_DENIED epoch=%llu\n",(unsigned long long)epoch);
    }
    assert(room_lease_accept(&r,1,live,(room_lease_sample){q,1}));
    assert(room_lease_usable(&r,9,live));assert(!room_lease_usable(&r,10,live));
    printf("MQTT_BOOT_NVS_EPOCH_OK epoch=%llu\n",(unsigned long long)epoch);fflush(stdout);
    if(epoch<3)esp_restart();
    puts("MQTT_BOOT_NVS_QEMU_PASS");fflush(stdout);
}
