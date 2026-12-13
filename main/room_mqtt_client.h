#ifndef ROOM_MQTT_CLIENT_H
#define ROOM_MQTT_CLIENT_H
#include <stdbool.h>
#include <stdint.h>
#include "room_buderus.h"
typedef struct {
    char hostname[128], username[64], password[96], client_id[33], controller_id[32], ca_pem[3072];
    uint16_t port;
    bool telemetry_acl_confirmed;
} room_mqtt_client_config;
typedef bool (*room_mqtt_client_gate)(void);
/* Once per boot. Only protected, explicitly approved credentials. Gate
 * callbacks run in MQTT/manager tasks; must be nonblocking and thread-safe.
 * online checks STA only, not AP. Optional separate control gate is NULL
 * until controller watchdog/fallback behavior has been qualified. */
bool room_mqtt_client_start(const room_mqtt_client_config *, room_mqtt_client_gate online,
                           room_mqtt_client_gate authorized, room_mqtt_client_gate control_authorized);
uint32_t room_mqtt_client_boiler_snapshot(uint64_t now_ms, uint64_t max_age_ms, int32_t out[ROOM_BOILER_COUNT]);
#endif
