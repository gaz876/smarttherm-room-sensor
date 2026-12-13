#ifndef SMART_MQTT_H
#define SMART_MQTT_H
/* Restricted MQTT 3.1.1 wire adapter for a single authorized SmartTherm peer.
 * No sockets, allocator, retained store, external forwarding, or logger.
 * Application owner terminates slow peers/expired leases and clears state on
 * transport loss (no stored Last Will or retain replay), never replays
 * temperature, handles authenticated samples
 * and scopes the TCP listener itself. Arbitrary MQTT clients are out of scope.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    SMART_MQTT_PACKET_CAP = 2048,
    SMART_MQTT_DISCOVERY_CAP = 8192,
    SMART_MQTT_REPLY_CAP = 516,
    SMART_MQTT_ID_CAP = 32,
    SMART_MQTT_USERNAME_CAP = 64,
    SMART_MQTT_PASSWORD_CAP = 128,
    SMART_MQTT_TELEMETRY_CAP = 32,
};

typedef struct {
    const char *id, *username, *password; /* Nonempty, NUL-terminated. */
} smart_mqtt_cfg;
typedef struct {
    bool connected, subscribed;
    uint16_t keepalive_seconds;
} smart_mqtt;

typedef enum {
    SMART_MQTT_FRAME_INVALID = -1,
    SMART_MQTT_FRAME_INCOMPLETE = 0,
    SMART_MQTT_FRAME_COMPLETE = 1,
} smart_mqtt_framing;
typedef enum {
    SMART_MQTT_CLOSE = -1, /* No reply; caller must close. */
    SMART_MQTT_OK = 0,
    SMART_MQTT_REFUSE = 1, /* Finish sending reply, then close. */
    SMART_MQTT_DISCONNECT = 2,
} smart_mqtt_result;

/* topic/payload are bounded borrowed byte spans and never NUL-terminated by
 * this adapter. 'retain_requested' is a live publisher's bit, not a replay. */
typedef void (*smart_mqtt_telemetry)(void *ctx, const char *topic,
    size_t topic_len, const char *payload, size_t payload_len,
    bool retain_requested);

bool smart_mqtt_config_valid(const smart_mqtt_cfg *cfg);
/* Finds the first frame in a possibly fragmented/batched stream. *total is
 * zero before the length header is known, otherwise the first frame's size. */
smart_mqtt_framing smart_mqtt_frame_size(const uint8_t *bytes, size_t n,
                                        size_t *total);
/* Only for frames rejected by frame_size(). After authentication, recognize
 * a large retained ArduinoHA discovery PUBLISH so the socket can discard it
 * by length without storing or dispatching its payload. COMPLETE here means
 * the prefix is validated, not that the whole packet is buffered. */
smart_mqtt_framing smart_mqtt_discard_prefix(const smart_mqtt *state,
    const smart_mqtt_cfg *cfg,const uint8_t *bytes,size_t n,size_t *total);
/* Processes exactly one complete frame. reply[SMART_MQTT_REPLY_CAP] may not
 * alias bytes. Keep cfg unchanged during the authenticated socket lifetime.
 * Initialize state to zero for every new socket, and close after
 * any return other than SMART_MQTT_OK. Callback must not re-enter this core. */
smart_mqtt_result smart_mqtt_rx(smart_mqtt *state, const smart_mqtt_cfg *cfg,
    const uint8_t *bytes, size_t n, uint8_t reply[SMART_MQTT_REPLY_CAP],
    size_t *reply_len, smart_mqtt_telemetry telemetry, void *ctx);
/* Emits only a non-retained, non-retrying QoS0 update to the exact authorized
 * temperature topic with PrecisionP3 integer millidegrees; offline tests only. */
size_t smart_mqtt_temperature(const smart_mqtt *state, const smart_mqtt_cfg *cfg,
    const char *payload, size_t len, uint8_t *out, size_t cap);
#endif
