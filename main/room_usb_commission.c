#include "room_usb_commission.h"
#include "sdkconfig.h"
#include "room_wifi_secure_store.h"
#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#if defined(CONFIG_ROOM_WITH_AP_SETUP) || defined(CONFIG_ROOM_WITH_ADMIN_HTTPS) || defined(CONFIG_ROOM_WITH_EXTERNAL_MQTT) || defined(CONFIG_ROOM_WITH_CLOUD) || defined(CONFIG_ROOM_WITH_COMPAT_MQTT)
#error "Commissioning image is physically local and must not enable network services"
#endif
#define ST_LEASE_US INT64_C(60000000)
#define ST_WAIT_US INT64_C(15000000)
static uint8_t data[4096];
static bool exact(uint8_t *p,size_t n,int64_t started) {
    while (n && gpio_get_level(GPIO_NUM_9)==0) {
        int64_t now=esp_timer_get_time();
        if (now<started || now-started>=ST_LEASE_US) return false;
        int got=usb_serial_jtag_read_bytes(p,n,pdMS_TO_TICKS(40));
        if (got<0 || (size_t)got>n) return false;
        if (got) {p+=got;n-=(size_t)got;}
    }
    int64_t now=esp_timer_get_time();
    return !n && gpio_get_level(GPIO_NUM_9)==0 && now>=started && now-started<ST_LEASE_US;
}
static void reply(const char *msg) {
    (void)usb_serial_jtag_write_bytes(msg,strlen(msg),pdMS_TO_TICKS(100));
}
void room_usb_commission_run(unsigned key) {
    if (key>=6u || !room_secure_init(key)) return;
    gpio_config_t button={.pin_bit_mask=UINT64_C(1)<<GPIO_NUM_9,.mode=GPIO_MODE_INPUT,
                          .pull_up_en=GPIO_PULLUP_ENABLE,.intr_type=GPIO_INTR_DISABLE};
    if (gpio_config(&button)!=ESP_OK) return;
    usb_serial_jtag_driver_config_t d={.tx_buffer_size=128,.rx_buffer_size=512};
    if (usb_serial_jtag_driver_install(&d)!=ESP_OK) return;
    const int64_t opened=esp_timer_get_time();
    reply("STC WAIT: hold BOOT now\n");
    /* Require a high-to-low transition after app startup, not the ROM strap. */
    bool released=false,pressed=false;
    for (;;) {
        const int64_t t=esp_timer_get_time();
        if (t<opened || t-opened>=ST_WAIT_US) break;
        if (gpio_get_level(GPIO_NUM_9)!=0) released=true;
        else if (released) {pressed=true;break;}
        vTaskDelay(pdMS_TO_TICKS(20)?pdMS_TO_TICKS(20):1);
    }
    if (pressed) {
        reply("STC READY\n");
        const int64_t start=esp_timer_get_time();
        for (unsigned count=0;count<=ROOM_SERVICE_SECRET_COUNT;count++) {
            uint8_t h[8]={0};
            if (!exact(h,sizeof h,start) || memcmp(h,"STC1",4) || h[7]) break;
            const size_t n=((size_t)h[5]<<8)|h[6];
            if (!n || n>sizeof data || !exact(data,n,start)) break;
            const bool ok=room_secure_commission_write(h[4],data,n);
            enroll_wipe(data,sizeof data);
            reply(ok?"STC OK\n":"STC REFUSED\n");
            if (!ok) break;
        }
    }
    enroll_wipe(data,sizeof data);
    (void)usb_serial_jtag_driver_uninstall();
}
