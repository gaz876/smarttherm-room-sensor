#include "room_memory_probe.h"
#include "room_mqtt_owner.h"
#include "room_sensor_service.h"
#include "room_i2c_retry.h"
#include "room_board.h"
#include "room_runtime.h"
#include "room_network.h"
#include "room_settings_nvs.h"
#include "driver/i2c_master.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#ifdef CONFIG_ROOM_WITH_LOCAL_OTA
#include "room_ota.h"
#ifdef CONFIG_ROOM_OTA_QEMU_FIXTURE
void room_ota_qemu_fixture(void);
#ifdef CONFIG_ROOM_COMPAT_QEMU_LOAD
void room_compat_qemu_start(void);
#ifdef CONFIG_ROOM_COMPAT_QEMU_TLS
bool room_compat_qemu_tls_start(void);
#endif
#endif
#endif
#endif
_Static_assert(ROOM_I2C_PINS_VALID(CONFIG_ROOM_I2C_SDA, CONFIG_ROOM_I2C_SCL), "invalid I2C pin mapping");
static const char *TAG="room_sensor";
_Static_assert(ROOM_SETTINGS_MIN_MS==ROOM_MIN_INTERVAL_MS && ROOM_SETTINGS_MAX_MS==ROOM_MAX_INTERVAL_MS, "settings interval mismatch");
static portMUX_TYPE snapshot_lock=portMUX_INITIALIZER_UNLOCKED;
static room_handoff_idf mqtt_handoff=ROOM_HANDOFF_IDF_INITIALIZER;
static room_measure published;
static room_settings_result published_settings=ROOM_SETTINGS_IO_ERROR;
static room_settings published_config;
static bool runtime_ready;
static struct {
    uint32_t ticket;
    room_command_state state;
    room_settings desired;
    bool reset;
    room_settings_result result;
} command;
static void publish_snapshot(const room_measure *m, room_settings config, room_settings_result status) {
    portENTER_CRITICAL(&snapshot_lock);
    published=*m;
    published_config=config;
    published_settings=status;
    portEXIT_CRITICAL(&snapshot_lock);
}
room_status room_runtime_snapshot(sht40_sample *out, room_settings_result *settings_status) {
    room_measure copy;
    portENTER_CRITICAL(&snapshot_lock);
    copy=published;
    if (settings_status) *settings_status=published_settings;
    portEXIT_CRITICAL(&snapshot_lock);
    return room_snapshot(&copy,(uint64_t)(esp_timer_get_time()/1000),out);
}
bool room_runtime_request_settings(room_settings desired, bool reset, uint32_t *ticket) {
    if (!ticket || (!reset && !room_settings_valid(desired))) return false;
    bool accepted=false;
    portENTER_CRITICAL(&snapshot_lock);
    if (runtime_ready && command.state!=ROOM_COMMAND_PENDING && command.ticket<UINT32_MAX) {
        command.ticket++;
        command.desired=desired;
        command.reset=reset;
        command.state=ROOM_COMMAND_PENDING;
        *ticket=command.ticket;
        accepted=true;
    }
    portEXIT_CRITICAL(&snapshot_lock);
    return accepted;
}
room_command_state room_runtime_settings_result(uint32_t ticket, room_settings_result *result) {
    room_command_state state=ROOM_COMMAND_UNKNOWN;
    portENTER_CRITICAL(&snapshot_lock);
    if (runtime_ready && ticket && ticket==command.ticket) {
        state=command.state;
        if (state==ROOM_COMMAND_DONE && result) *result=command.result;
    }
    portEXIT_CRITICAL(&snapshot_lock);
    return state;
}
bool room_runtime_settings(room_settings *active, room_settings_result *status) {
    if (!active) return false;
    portENTER_CRITICAL(&snapshot_lock);
    bool ready=runtime_ready;
    if (ready) {
        *active=published_config;
        if (status) *status=published_settings;
    }
    portEXIT_CRITICAL(&snapshot_lock);
    return ready;
}
static bool same_settings(room_settings a, room_settings b) {
    return a.interval_ms==b.interval_ms && a.correction_mdeg==b.correction_mdeg;
}
/* Only the measurement owner writes NVS or changes the measurement model. */
static void service_settings(room_mqtt_owner *owner, room_settings *active, room_settings defaults,
                             room_settings_result *status, const room_settings_store *store,
                             room_sensor_service *exchange) {
    room_measure *m=&owner->measure;
    room_settings desired;
    bool reset;
    portENTER_CRITICAL(&snapshot_lock);
    bool pending=command.state==ROOM_COMMAND_PENDING;
    desired=command.desired;
    reset=command.reset;
    portEXIT_CRITICAL(&snapshot_lock);
    if (!pending) return;
    room_sensor_service_invalidate(exchange,&mqtt_handoff);
    if (reset) desired=defaults;
    room_settings_result result=room_settings_save(store,desired,reset);
    if (result==ROOM_SETTINGS_OK || result==ROOM_SETTINGS_UNCHANGED) {
        room_settings actual;
        room_settings_result readback=room_settings_load(store,defaults,&actual);
        if (readback!=ROOM_SETTINGS_OK || !same_settings(actual,desired)) {
            result=readback==ROOM_SETTINGS_OK ? ROOM_SETTINGS_IO_ERROR : readback;
            /* A missing record after an acknowledged save is not a safe default. */
            if (result==ROOM_SETTINGS_MISSING) result=ROOM_SETTINGS_IO_ERROR;
        } else {
            if (!same_settings(*active,actual) || (*status!=ROOM_SETTINGS_OK && *status!=ROOM_SETTINGS_MISSING)) {
                if (room_owner_configure(owner,actual.interval_ms,actual.correction_mdeg/1000.0,(uint64_t)(esp_timer_get_time()/1000)))
                    *active=actual;
                else result=ROOM_SETTINGS_IO_ERROR;
            }
        }
    }
    /* Failed or ambiguous writes never change active settings. A later reboot may
     * load a record actually committed before a failure was reported. */
    *status=(result==ROOM_SETTINGS_OK || result==ROOM_SETTINGS_UNCHANGED) ? ROOM_SETTINGS_OK : result;
    room_sensor_service_invalidate(exchange,&mqtt_handoff);
    portENTER_CRITICAL(&snapshot_lock);
    published=*m;
    published_config=*active;
    published_settings=*status;
    command.result=result;
    command.state=ROOM_COMMAND_DONE;
    portEXIT_CRITICAL(&snapshot_lock);
}
static bool tx(void *ctx,uint8_t cmd) {
    return i2c_master_transmit((i2c_master_dev_handle_t)ctx,&cmd,1,50)==ESP_OK;
}
static bool rx(void *ctx,uint8_t *data,size_t len) {
    return i2c_master_receive((i2c_master_dev_handle_t)ctx,data,len,50)==ESP_OK;
}
static uint64_t now_ms(void *ctx) { (void)ctx; return (uint64_t)(esp_timer_get_time()/1000); }
static void wait_ms(void *ctx,uint32_t ms) {
    (void)ctx;
    /* Round UP and add one tick to account for partial first tick. */
    const TickType_t ticks=(TickType_t)(((uint64_t)ms*configTICK_RATE_HZ+999)/1000+1);
    vTaskDelay(ticks);
}
typedef struct {
    i2c_master_bus_config_t cfg;
    i2c_device_config_t device;
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t dev;
} sensor_i2c;
static bool checked(esp_err_t err, const char *operation) {
    if (err==ESP_OK) return true;
    ESP_LOGW(TAG,"I2C %s failed: %d",operation,(int)err);
    return false;
}
static bool create_bus(void *ctx) {
    sensor_i2c *s=ctx;
    i2c_master_bus_handle_t bus=NULL;
    if (!checked(i2c_new_master_bus(&s->cfg,&bus),"create bus")) return false;
    s->bus=bus;
    return true;
}
static bool add_device(void *ctx) {
    sensor_i2c *s=ctx;
    i2c_master_dev_handle_t dev=NULL;
    if (!checked(i2c_master_bus_add_device(s->bus,&s->device,&dev),"add device")) return false;
    s->dev=dev;
    return true;
}
static void reset_bus(void *ctx) {
    sensor_i2c *s=ctx;
    (void)checked(i2c_master_bus_reset(s->bus),"reset bus");
}
static bool remove_device(void *ctx) {
    sensor_i2c *s=ctx;
    if (!checked(i2c_master_bus_rm_device(s->dev),"remove device")) return false;
    s->dev=NULL;
    return true;
}
static bool delete_bus(void *ctx) {
    sensor_i2c *s=ctx;
    if (!checked(i2c_del_master_bus(s->bus),"delete bus")) return false;
    s->bus=NULL;
    return true;
}
void app_main(void) {
    room_mqtt_owner owner;
    room_sensor_service exchange={0};
    room_measure *m=&owner.measure;
    const room_settings defaults={CONFIG_ROOM_SAMPLE_INTERVAL_S*1000u,0};
    room_settings settings=defaults;
    room_settings_result settings_status=ROOM_SETTINGS_IO_ERROR;
    esp_err_t nvs_status=nvs_flash_init();
    const room_settings_store store=room_nvs_store();
#ifdef CONFIG_ROOM_OTA_QEMU_FIXTURE
    if (nvs_status==ESP_OK) {
#ifdef CONFIG_ROOM_COMPAT_QEMU_LOAD
        room_compat_qemu_start();
#ifdef CONFIG_ROOM_COMPAT_QEMU_TLS
        if (!room_compat_qemu_tls_start()) ESP_LOGE(TAG,"ROOM_QEMU_TLS_FAIL start");
#endif
#endif
        room_ota_qemu_fixture();
    }
#endif
    if (nvs_status==ESP_OK) {
        settings_status=room_settings_load(&store,defaults,&settings);
    } else {
        ESP_LOGW(TAG,"NVS init failed: %d; retained partition",(int)nvs_status);
    }
    ESP_LOGI(TAG,"Measurement settings status=%d interval=%lu ms correction=%ld mdeg",
        (int)settings_status,(unsigned long)settings.interval_ms,(long)settings.correction_mdeg);
    room_owner_init(&owner);
    if (!room_owner_configure(&owner,settings.interval_ms,settings.correction_mdeg/1000.0,now_ms(NULL)) ||
        !ROOM_I2C_PINS_VALID(CONFIG_ROOM_I2C_SDA, CONFIG_ROOM_I2C_SCL)) { ESP_LOGE(TAG,"Invalid configuration"); return; }
    publish_snapshot(m,settings,settings_status);
    portENTER_CRITICAL(&snapshot_lock);
    command.ticket=0;
    command.state=ROOM_COMMAND_UNKNOWN;
    runtime_ready=true;
    portEXIT_CRITICAL(&snapshot_lock);
    /* Internal only: no session is opened and no listener is started here. */
    if (!room_handoff_idf_init(&mqtt_handoff,ROOM_MAX_INTERVAL_MS)) ESP_LOGW(TAG,"MQTT handoff unavailable");
    if (!room_network_start(CONFIG_ROOM_WIFI_HMAC_KEY_ID)) ESP_LOGW(TAG,"Network task unavailable");
    sensor_i2c sensor={
        .cfg={.i2c_port=I2C_NUM_0,.sda_io_num=CONFIG_ROOM_I2C_SDA,
            .scl_io_num=CONFIG_ROOM_I2C_SCL,.clk_source=I2C_CLK_SRC_DEFAULT,.glitch_ignore_cnt=7},
        .device={.dev_addr_length=I2C_ADDR_BIT_LEN_7,.device_address=0x44,.scl_speed_hz=100000}};
    room_i2c_retry retry={0};
    const room_i2c_ops ops={&sensor,create_bus,add_device,reset_bus,remove_device,delete_bus};
    room_bus io={NULL,tx,rx,wait_ms,now_ms};
    uint64_t retry_at=0, resource_at=0;
#ifdef CONFIG_ROOM_WITH_LOCAL_OTA
    uint64_t health_at=0;
#endif
    for (;;) {
        const uint64_t resource_now=now_ms(NULL);
#ifdef CONFIG_ROOM_WITH_LOCAL_OTA
        if (resource_now>=health_at) {
            room_ota_health_poll();
            health_at=resource_now+1000u;
        }
#endif
        if (resource_now>=resource_at) {
            room_memory_snapshot rs;
            if (room_memory_sample(&rs))
                ESP_LOGI(TAG,"Lab resources internal_free=%zu internal_min=%zu internal_largest=%zu measurement_stack_min=%zu",
                         rs.free_internal,rs.minimum_internal,rs.largest_internal,rs.task_stack_min);
            resource_at=resource_now+60000u;
        }
        service_settings(&owner,&settings,defaults,&settings_status,nvs_status==ESP_OK ? &store : NULL,&exchange);
        if (owner.fault) break;
        if (!retry.ready) {
            if (now_ms(NULL)<retry_at) { wait_ms(NULL,50); continue; }
            room_sensor_service_invalidate(&exchange,&mqtt_handoff);
            uint32_t delay=room_i2c_prepare(&retry,&ops);
            if (delay) { retry_at=now_ms(NULL)+delay; wait_ms(NULL,50); continue; }
            if (!room_owner_recover(&owner,now_ms(NULL))) break;
            publish_snapshot(m,settings,settings_status);
            io.ctx=sensor.dev;
            ESP_LOGI(TAG,"I2C ready; awaiting valid measurement");
        }
        bool exchange_allowed=settings_status==ROOM_SETTINGS_OK || settings_status==ROOM_SETTINGS_MISSING;
        if (exchange_allowed) room_sensor_service_begin(&exchange,&owner,&mqtt_handoff,now_ms(NULL));
        else room_sensor_service_invalidate(&exchange,&mqtt_handoff);
        bool attempted=room_owner_poll(&owner,&io);
        if (exchange_allowed) room_sensor_service_finish(&exchange,&owner,&mqtt_handoff,now_ms(NULL));
        publish_snapshot(m,settings,settings_status);
        if (owner.fault) break;
        if (attempted) {
            sht40_sample s;
            room_status status=room_snapshot(m,now_ms(NULL),&s);
            if (status==ROOM_OK) ESP_LOGI(TAG,"T=%.2f C RH=%.2f %%",s.temperature,s.humidity);
            else ESP_LOGW(TAG,"No valid measurement: %d",(int)status);
            uint32_t delay=room_i2c_observe(&retry,status==ROOM_OK,status==ROOM_IO_ERROR);
            if (delay) {
                room_sensor_service_invalidate(&exchange,&mqtt_handoff);
                io.ctx=NULL;
                ESP_LOGW(TAG,"I2C recovery scheduled");
                retry_at=now_ms(NULL)+delay;
                wait_ms(NULL,50);
                continue;
            }
        }
        wait_ms(NULL,50);
    }
    /* A latched owner fault must not leave the settings queue accepting work
     * from a task that is about to exit. No implicit restart or new bus. */
    portENTER_CRITICAL(&snapshot_lock);
    published=*m;
    published_config=settings;
    published_settings=settings_status;
    runtime_ready=false;
    command.state=ROOM_COMMAND_UNKNOWN;
    portEXIT_CRITICAL(&snapshot_lock);
    room_handoff_idf_stop(&mqtt_handoff);
    ESP_LOGE(TAG,"Measurement owner fault; restart required");
    if (retry.device && remove_device(&sensor)) retry.device=false;
    if (retry.bus && !retry.device) (void)delete_bus(&sensor);
}
