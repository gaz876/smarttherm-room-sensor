#ifndef ROOM_MQTT_STORE_BINDING_H
#define ROOM_MQTT_STORE_BINDING_H
#include "room_mqtt_owner.h"
/* Qualification only. Trusted result comes from the measurement owner, never
 * from network data. Store copies this stamp by value. Single owner task;
 * caller must independently bind the live broker association and topic/role.
 * No persistence, receiver lease, or proof of delivery after packet creation. */
typedef struct {
    uint64_t association, ticket, settings, acquisition, deadline;
} room_store_stamp;
bool room_store_capture(room_mqtt_owner *,const room_owner_result *,uint64_t,
    const void *,size_t,uint64_t,room_store_stamp *);
bool room_store_current(room_mqtt_owner *,const room_owner_result *,
    const room_store_stamp *,uint64_t,const void *,size_t,uint64_t);
#endif
