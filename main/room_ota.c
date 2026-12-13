#include "room_ota.h"
#include "room_runtime.h"
#include "sdkconfig.h"

#if defined(CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE) && defined(CONFIG_SECURE_SIGNED_ON_UPDATE) && !defined(CONFIG_BOOTLOADER_APP_ANTI_ROLLBACK)
#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "psa/crypto.h"
#include <string.h>

#define OTA_US INT64_C(120000000)
#define OTA_HEALTH_US INT64_C(30000000)
#define OTA_SLOT_BYTES 0x160000u
#define OTA_MIN_BYTES 256u
static portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
static bool busy,staged;
static room_ota_receipt receipt;
static const esp_partition_t *staged_part;
static uint8_t block[1024]; /* held by the operation owner only */
static int64_t healthy_since;
static uint64_t first_sample,last_sample;
static bool health_qualified;

static bool take(void) {
    portENTER_CRITICAL(&mux);
    bool ok=!busy;
    if(ok)busy=true;
    portEXIT_CRITICAL(&mux);
    return ok;
}
static void release(void) {
    portENTER_CRITICAL(&mux);busy=false;portEXIT_CRITICAL(&mux);
}
static void forget(void) {
    staged=false;staged_part=NULL;receipt=(room_ota_receipt){0};
}
static bool same(const esp_partition_t *a,const esp_partition_t *b) {
    return a&&b&&a->address==b->address&&a->size==b->size&&a->type==b->type&&a->subtype==b->subtype;
}
static const esp_partition_t *slot(unsigned n) {
    const esp_partition_t *p=esp_partition_find_first(ESP_PARTITION_TYPE_APP,
        n?ESP_PARTITION_SUBTYPE_APP_OTA_1:ESP_PARTITION_SUBTYPE_APP_OTA_0,NULL);
    return p&&p->address==(n?0x280000u:0x120000u)&&p->size==OTA_SLOT_BYTES?p:NULL;
}
static const esp_partition_t *active_slot(void) {
    const esp_partition_t *a=slot(0),*b=slot(1);
    const esp_partition_t *d=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_OTA,NULL);
    const esp_partition_t *p=esp_ota_get_running_partition();
    if(!a||!b||!d||d->address!=0x10000u||d->size!=0x2000u||!same(p,esp_ota_get_boot_partition()))return NULL;
    return same(p,a)||same(p,b)?p:NULL;
}
static bool time_ok(int64_t start) {
    const int64_t now=esp_timer_get_time();
    return start>=0&&now>=start&&now-start<OTA_US;
}
static bool eq_digest(const uint8_t a[32],const uint8_t b[32]) {
    unsigned mismatch=0;
    for(size_t i=0;i<32;i++)mismatch|=a[i]^b[i];
    return mismatch==0;
}
static esp_err_t read_digest(const esp_partition_t *p,size_t bytes,uint8_t out[32],int64_t start) {
    psa_hash_operation_t h=PSA_HASH_OPERATION_INIT;
    esp_err_t err=ESP_FAIL;
    size_t produced=0;
    if(psa_crypto_init()!=PSA_SUCCESS||psa_hash_setup(&h,PSA_ALG_SHA_256)!=PSA_SUCCESS)goto done;
    for(size_t off=0;off<bytes;) {
        if(!time_ok(start)){err=ESP_ERR_TIMEOUT;goto done;}
        size_t n=bytes-off;
        if(n>sizeof block)n=sizeof block;
        err=esp_partition_read(p,off,block,n);
        if(err!=ESP_OK)goto done;
        if(psa_hash_update(&h,block,n)!=PSA_SUCCESS){err=ESP_FAIL;goto done;}
        off+=n;
    }
    err=psa_hash_finish(&h,out,32,&produced)==PSA_SUCCESS&&produced==32?ESP_OK:ESP_FAIL;
done:
    (void)psa_hash_abort(&h);
    return err;
}

esp_err_t room_ota_upload(size_t total,room_ota_reader reader,room_ota_auth auth,void *ctx,room_ota_receipt *out) {
    if(!reader||!auth||!out||total<OTA_MIN_BYTES||total>OTA_SLOT_BYTES)return ESP_ERR_INVALID_ARG;
    *out=(room_ota_receipt){0};
    if(!auth(ctx,ROOM_OTA_UPLOAD)||!take())return ESP_ERR_INVALID_STATE;
    const int64_t start=esp_timer_get_time();
    esp_err_t err=ESP_ERR_INVALID_STATE;
    const esp_partition_t *cur=active_slot();
    const esp_partition_t *target=cur?slot(cur->subtype==ESP_PARTITION_SUBTYPE_APP_OTA_0):NULL;
    esp_ota_img_states_t state;
    esp_ota_handle_t handle=0;
    bool opened=false;
    psa_hash_operation_t h=PSA_HASH_OPERATION_INIT;
    uint8_t digest[32],written[32];
    size_t produced=0;
    if(!target||same(cur,target)||esp_ota_get_state_partition(cur,&state)!=ESP_OK||state!=ESP_OTA_IMG_VALID)goto done;
    if(!auth(ctx,ROOM_OTA_UPLOAD))goto done;
    forget();
    /* Erase only the exact inactive slot, including any previous trailing bytes. */
    if(psa_crypto_init()!=PSA_SUCCESS||psa_hash_setup(&h,PSA_ALG_SHA_256)!=PSA_SUCCESS){err=ESP_FAIL;goto done;}
    err=esp_ota_begin(target,OTA_SIZE_UNKNOWN,&handle);
    if(err!=ESP_OK)goto done;
    opened=true;
    for(size_t off=0;off<total;) {
        size_t n=total-off;
        if(n>sizeof block)n=sizeof block;
        if(!time_ok(start)){err=ESP_ERR_TIMEOUT;goto done;}
        if(!auth(ctx,ROOM_OTA_UPLOAD)){err=ESP_ERR_INVALID_STATE;goto done;}
        const ssize_t got=reader(ctx,block,n);
        if(got<=0||(size_t)got>n||!time_ok(start)){err=ESP_ERR_TIMEOUT;goto done;}
        if(!auth(ctx,ROOM_OTA_UPLOAD)){err=ESP_ERR_INVALID_STATE;goto done;}
        if(psa_hash_update(&h,block,(size_t)got)!=PSA_SUCCESS){err=ESP_FAIL;goto done;}
        err=esp_ota_write(handle,block,(size_t)got);
        if(err!=ESP_OK)goto done;
        off+=(size_t)got;
    }
    if(psa_hash_finish(&h,digest,sizeof digest,&produced)!=PSA_SUCCESS||produced!=sizeof digest){err=ESP_FAIL;goto done;}
    /* esp_ota_end frees handle and invokes native signed ESP_IMAGE_VERIFY. */
    err=esp_ota_end(handle);opened=false;
    if(err!=ESP_OK)goto done;
    esp_app_desc_t desc;
    err=esp_ota_get_partition_description(target,&desc);
    if(err!=ESP_OK)goto done;
    const esp_app_desc_t *running=esp_app_get_description();
    if(!running||memcmp(desc.project_name,running->project_name,sizeof desc.project_name)!=0||
       desc.secure_version<running->secure_version){err=ESP_ERR_INVALID_ARG;goto done;}
    err=read_digest(target,total,written,start);
    if(err!=ESP_OK)goto done;
    if(!eq_digest(digest,written)){err=ESP_ERR_INVALID_CRC;goto done;}
    if(!auth(ctx,ROOM_OTA_UPLOAD)){err=ESP_ERR_INVALID_STATE;goto done;}
    receipt.length=total;
    memcpy(receipt.digest,digest,sizeof digest);
    staged_part=target;staged=true;*out=receipt;
    err=ESP_OK;
done:
    if(opened)(void)esp_ota_abort(handle);
    (void)psa_hash_abort(&h);
    release();
    return err;
}

esp_err_t room_ota_select_boot(const room_ota_receipt *expected,room_ota_auth auth,void *ctx) {
    if(!expected||!auth)return ESP_ERR_INVALID_ARG;
    if(!auth(ctx,ROOM_OTA_SELECT_BOOT)||!take())return ESP_ERR_INVALID_STATE;
    esp_err_t err=ESP_ERR_INVALID_STATE;
    uint8_t digest[32];
    const esp_partition_t *cur=active_slot();
    esp_ota_img_states_t state;
    if(!cur||esp_ota_get_state_partition(cur,&state)!=ESP_OK||state!=ESP_OTA_IMG_VALID||
       !staged||!staged_part||same(cur,staged_part)||expected->length!=receipt.length||
       !eq_digest(expected->digest,receipt.digest))goto done;
    err=read_digest(staged_part,receipt.length,digest,esp_timer_get_time());
    if(err!=ESP_OK){forget();goto done;}
    if(!eq_digest(digest,receipt.digest)){err=ESP_ERR_INVALID_CRC;forget();goto done;}
    if(!auth(ctx,ROOM_OTA_SELECT_BOOT)){err=ESP_ERR_INVALID_STATE;goto done;}
    /* Re-validates image and signer, updates otadata; does not reboot. */
    err=esp_ota_set_boot_partition(staged_part);
    forget();
done:
    release();
    return err;
}

static bool trial(void) {
    const esp_partition_t *p=active_slot();
    esp_ota_img_states_t state;
    return p&&esp_ota_get_state_partition(p,&state)==ESP_OK&&state==ESP_OTA_IMG_PENDING_VERIFY;
}
static bool snapshot(sht40_sample *s) {
    room_settings_result status;
    if(room_runtime_snapshot(s,&status)!=ROOM_OK)return false;
    return s->valid&&(status==ROOM_SETTINGS_OK||status==ROOM_SETTINGS_MISSING);
}
static void reset_health(void) {
    healthy_since=0;first_sample=last_sample=0;health_qualified=false;
}
void room_ota_health_poll(void) {
    if(!take())return;
    if(!trial()){reset_health();release();return;}
    const int64_t now=esp_timer_get_time();
    sht40_sample observed;
    if(!snapshot(&observed)){reset_health();release();return;}
    if(!healthy_since){healthy_since=now;first_sample=observed.measured_ms;}
    last_sample=observed.measured_ms;
    health_qualified=now>=healthy_since&&now-healthy_since>=OTA_HEALTH_US&&last_sample>first_sample;
    release();
}
esp_err_t room_ota_confirm_trial(room_ota_auth auth,void *ctx) {
    if(!auth)return ESP_ERR_INVALID_ARG;
    if(!auth(ctx,ROOM_OTA_ACCEPT_TRIAL)||!take())return ESP_ERR_INVALID_STATE;
    sht40_sample observed;
    esp_err_t err=trial()&&health_qualified&&snapshot(&observed)&&observed.measured_ms>=last_sample&&auth(ctx,ROOM_OTA_ACCEPT_TRIAL)
        ?esp_ota_mark_app_valid_cancel_rollback():ESP_ERR_INVALID_STATE;
    if(err==ESP_OK)reset_health();
    release();
    return err;
}
esp_err_t room_ota_reject_trial(room_ota_auth auth,void *ctx) {
    if(!auth)return ESP_ERR_INVALID_ARG;
    if(!auth(ctx,ROOM_OTA_REJECT_TRIAL)||!take())return ESP_ERR_INVALID_STATE;
    /* Only after an independently approved response has drained. Success restarts. */
    esp_err_t err=trial()&&esp_ota_check_rollback_is_possible()&&auth(ctx,ROOM_OTA_REJECT_TRIAL)
        ?esp_ota_mark_app_invalid_rollback_and_reboot():ESP_ERR_INVALID_STATE;
    release();
    return err;
}
#else
esp_err_t room_ota_upload(size_t n,room_ota_reader r,room_ota_auth a,void *c,room_ota_receipt *o) {
    (void)n;(void)r;(void)a;(void)c;(void)o;return ESP_ERR_NOT_SUPPORTED;
}
esp_err_t room_ota_select_boot(const room_ota_receipt *e,room_ota_auth a,void *c) {
    (void)e;(void)a;(void)c;return ESP_ERR_NOT_SUPPORTED;
}
esp_err_t room_ota_confirm_trial(room_ota_auth a,void *c) { (void)a;(void)c;return ESP_ERR_NOT_SUPPORTED; }
esp_err_t room_ota_reject_trial(room_ota_auth a,void *c) { (void)a;(void)c;return ESP_ERR_NOT_SUPPORTED; }
void room_ota_health_poll(void) {}
#endif
