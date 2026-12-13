#ifndef ROOM_WIFI_SECURE_STORE_H
#define ROOM_WIFI_SECURE_STORE_H
#include "room_wifi_enrollment.h"
#include "room_setup_identity.h"
/* Single owner. No other code may initialize or open room_wifi.
 * Key ID is externally approved; never search for or create a key. */
typedef enum { ROOM_SEC_UNAVAILABLE, ROOM_SEC_MISSING, ROOM_SEC_VALID, ROOM_SEC_ERROR } room_secure_status;
bool room_secure_init(unsigned key_id);
room_secure_status room_secure_load(room_enroll_profile *out);
room_enroll_store room_secure_store(void);
/* Separate read-only namespace. No identity writes or provisioning API. */
room_secure_status room_secure_identity_load(room_setup_identity *out);
/* Typed, read-only view of the same encrypted partition. Bootstrap owner
 * only; never returns values from fallback NVS or an unverified key. */
typedef enum {
    ROOM_SECRET_WEB_CERT, ROOM_SECRET_WEB_KEY, ROOM_SECRET_WEB_CA, ROOM_SECRET_WEB_ORIGIN,
    ROOM_SECRET_CLOUD_URL, ROOM_SECRET_CLOUD_TOKEN, ROOM_SECRET_MQTT_URI, ROOM_SECRET_MQTT_CA,
    ROOM_SECRET_MQTT_USER, ROOM_SECRET_MQTT_PASS, ROOM_SECRET_MQTT_ID, ROOM_SECRET_MQTT_ROLE,
    ROOM_SECRET_CONTROLLER_ID, ROOM_SECRET_TIME_SERVER, ROOM_SECRET_COMPAT_MQTT,
    ROOM_SERVICE_SECRET_COUNT
} room_service_secret;
bool room_secure_service_read(room_service_secret id, void *out, size_t cap, size_t *written);
/* Only available in the separately compiled USB-only commissioning image.
 * Caller must prove its physical lease before each call. 255 is setup identity. */
#ifdef CONFIG_ROOM_WITH_USB_COMMISSION
bool room_secure_commission_write(unsigned record,const uint8_t *input,size_t length);
#endif
#endif
