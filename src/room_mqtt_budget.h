#ifndef ROOM_MQTT_BUDGET_H
#define ROOM_MQTT_BUDGET_H
#include "room_mqtt_policy.h"
/* Offline, single-owner admission model. Init once, only before use.
 * No real sockets, authentication, packet allocation or queues. Authenticated
 * role and configured topic must come from trusted transport/configuration.
 * Four provisional slots, one outstanding operation per slot. */
enum { ROOM_MQTT_SLOTS=4 };
typedef struct {
    uint64_t session,operation,lease_until,operation_until;
    room_mqtt_role role;
    bool draining;
} room_mqtt_slot;
typedef struct { room_mqtt_slot slots[ROOM_MQTT_SLOTS]; uint64_t serial; } room_mqtt_budget;
/* Caller supplies zero-initialized storage; never reset while callbacks exist. */
uint64_t room_mqtt_admit(room_mqtt_budget *,room_mqtt_role,uint64_t,uint64_t);
uint64_t room_mqtt_begin(room_mqtt_budget *,uint64_t,room_mqtt_op,
    room_mqtt_span,room_mqtt_span,unsigned,bool,size_t,uint64_t,uint64_t);
/* Recheck immediately before sending; deadline never releases resources. */
bool room_mqtt_current(room_mqtt_budget *,uint64_t,uint64_t,uint64_t);
bool room_mqtt_finish(room_mqtt_budget *,uint64_t,uint64_t);
bool room_mqtt_drain(room_mqtt_budget *,uint64_t);
/* Must be called only after transport confirms actual socket/task closure. */
bool room_mqtt_closed(room_mqtt_budget *,uint64_t);
#endif
