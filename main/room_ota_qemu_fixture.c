/* QEMU-only native signed-stream, boot selection and rollback qualification.
 * This intentionally alters only a throwaway emulated flash, no web or Wi-Fi. */
#include "sdkconfig.h"
#if CONFIG_ROOM_WIFI_HMAC_KEY_ID != -1 || defined(CONFIG_SECURE_BOOT) || defined(CONFIG_SECURE_FLASH_ENC_ENABLED) || defined(CONFIG_BOOTLOADER_APP_ANTI_ROLLBACK)
#error "OTA fixture may use only the disposable unsigned-boot QEMU profile"
#endif
#if !defined(CONFIG_SECURE_SIGNED_ON_UPDATE) || !defined(CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE)
#error "Native OTA fixture needs signature verification and rollback"
#endif
#include "room_ota.h"
#include "esp_image_format.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdatomic.h>

#define CHECK(x) do { if (!(x)) {printf("ROOM_OTA_QEMU_FAIL %d\n",__LINE__);fflush(stdout);abort();} } while(0)
#ifdef CONFIG_ROOM_COMPAT_QEMU_TLS
static atomic_bool ota_active;
bool room_compat_qemu_ota_active(void) {return atomic_load(&ota_active);}
#endif
typedef struct {
    const esp_partition_t *running;
    size_t off, corrupt_at;
    room_ota_op authorized;
} run;
static bool allow(void *p,room_ota_op operation) {
    return ((run *)p)->authorized==operation;
}
static ssize_t pull(void *p,uint8_t *buf,size_t sz) {
    run *x=p;
    if (esp_partition_read(x->running,x->off,buf,sz)!=ESP_OK) return -1;
    if (x->corrupt_at>=x->off && x->corrupt_at-x->off<sz) buf[x->corrupt_at-x->off]^=1u;
    x->off+=sz;
#ifdef CONFIG_ROOM_COMPAT_QEMU_TLS
    /* Model a bounded request-body network wait so the native TLS workload
     * is actually scheduled during signed OTA, not only before/after it. */
    if ((x->off%65536u)==0u) vTaskDelay(pdMS_TO_TICKS(20)?pdMS_TO_TICKS(20):1);
#endif
    return (ssize_t)sz;
}
static void marker(uint8_t v) {
    nvs_handle_t h;
    CHECK(nvs_open("ota_qemu_only",NVS_READWRITE,&h)==ESP_OK);
    CHECK(nvs_set_u8(h,"step",v)==ESP_OK && nvs_commit(h)==ESP_OK);
    nvs_close(h);
}
static void fixture_task(void *arg) {
    (void)arg;
    const esp_partition_t *p=esp_ota_get_running_partition();
    CHECK(p);
    esp_ota_img_states_t status;
    CHECK(esp_ota_get_state_partition(p,&status)==ESP_OK);
    uint8_t step=0;
    nvs_handle_t h;
    if (nvs_open("ota_qemu_only",NVS_READONLY,&h)==ESP_OK) {
        CHECK(nvs_get_u8(h,"step",&step)==ESP_OK);
        nvs_close(h);
    }
    run x={.running=p,.authorized=ROOM_OTA_UPLOAD,.corrupt_at=SIZE_MAX};
    if (step==2) {
        CHECK(p->subtype==ESP_PARTITION_SUBTYPE_APP_OTA_0 && status==ESP_OTA_IMG_VALID);
        puts("ROOM_OTA_NATIVE_QEMU_PASS signed upload, separate selection, missing sensor refuses confirmation, rollback");
        fflush(stdout);
        vTaskDelete(NULL);return;
    }
    if (step==1) {
        CHECK(p->subtype==ESP_PARTITION_SUBTYPE_APP_OTA_1 && status==ESP_OTA_IMG_PENDING_VERIFY);
        x.authorized=ROOM_OTA_ACCEPT_TRIAL;
        CHECK(room_ota_confirm_trial(allow,&x)!=ESP_OK);
        puts("ROOM_OTA_TRIAL_UNHEALTHY_REFUSED");fflush(stdout);
        marker(2);
        x.authorized=ROOM_OTA_REJECT_TRIAL;
        CHECK(room_ota_reject_trial(allow,&x)==ESP_OK);
        esp_restart();
    }
#ifdef CONFIG_ROOM_COMPAT_QEMU_TLS
    atomic_store(&ota_active,true);
#endif
    CHECK(step==0 && p->subtype==ESP_PARTITION_SUBTYPE_APP_OTA_0 && status==ESP_OTA_IMG_VALID);
    const esp_partition_pos_t loc={.offset=p->address,.size=p->size};
    esp_image_metadata_t meta={0};
    CHECK(esp_image_verify(ESP_IMAGE_VERIFY,&loc,&meta)==ESP_OK &&
          meta.image_len>4096 && meta.image_len<=p->size);
    room_ota_receipt receipt;
    /* Flip a byte within the appended signature sector of a virtual copy. */
    x.corrupt_at=meta.image_len-4096u+52u;
    CHECK(room_ota_upload(meta.image_len,pull,allow,&x,&receipt)!=ESP_OK);
    CHECK(esp_ota_get_boot_partition()->address==p->address);
    printf("ROOM_OTA_CORRUPT_SIGNATURE_REFUSED stack_free=%u\n",
           (unsigned)uxTaskGetStackHighWaterMark(NULL));
    x.off=0;x.corrupt_at=SIZE_MAX;
    CHECK(room_ota_upload(meta.image_len,pull,allow,&x,&receipt)==ESP_OK);
    CHECK(esp_ota_get_boot_partition()->address==p->address);
    x.authorized=ROOM_OTA_SELECT_BOOT;
    room_ota_receipt wrong=receipt;wrong.digest[0]^=1u;
    CHECK(room_ota_select_boot(&wrong,allow,&x)!=ESP_OK);
    marker(1);
    CHECK(room_ota_select_boot(&receipt,allow,&x)==ESP_OK);
    printf("ROOM_OTA_NATIVE_STAGED_AND_SELECTED stack_free=%u\n",
           (unsigned)uxTaskGetStackHighWaterMark(NULL));fflush(stdout);
#ifdef CONFIG_ROOM_COMPAT_QEMU_TLS
    atomic_store(&ota_active,false);
#endif
    esp_restart();
}


void room_ota_qemu_fixture(void) {
    CHECK(xTaskCreate(fixture_task,"ota_qemu",16384,NULL,3,NULL)==pdPASS);
}
