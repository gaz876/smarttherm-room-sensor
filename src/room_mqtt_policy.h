#ifndef ROOM_MQTT_POLICY_H
#define ROOM_MQTT_POLICY_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* Offline policy only. The broker must supply a trusted authenticated role.
 * Serialize all calls in one owner; no network, allocation or credentials. */
enum { ROOM_MQTT_POLICY_TOPIC_MAX=127, ROOM_MQTT_POLICY_PAYLOAD_MAX=16 };
typedef enum { ROOM_MQTT_ROLE_NONE, ROOM_MQTT_ROLE_SENSOR, ROOM_MQTT_ROLE_RECEIVER } room_mqtt_role;
typedef enum { ROOM_MQTT_SEND, ROOM_MQTT_SUBSCRIBE, ROOM_MQTT_DELIVER } room_mqtt_op;
typedef struct { const char *bytes; size_t len; } room_mqtt_span;
/* Exact configured topic, QoS 0 only, no retain. Reject expired samples at
 * publication and delivery. Transport must separately enforce queue bounds. */
bool room_mqtt_policy_allow(room_mqtt_role,room_mqtt_op,room_mqtt_span,
    room_mqtt_span,unsigned,bool,size_t,uint64_t,uint64_t);
#endif
