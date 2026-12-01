#ifndef ROOM_SENSOR_SERVICE_H
#define ROOM_SENSOR_SERVICE_H
#include "room_mqtt_handoff_idf.h"
#include "room_mqtt_exchange.h"
/* One measurement task owns this state; transport only accesses the mailbox.
 * Session generation and link must originate in the authenticated supervisor.
 * No automatic network activation or permission to publish to the wire. */
typedef struct {
    room_handoff_id id;
    room_lease_request request;
    uint64_t deadline;
    bool active;
} room_sensor_service;
/* Call immediately before measurement polling, and after successful polling.
 * now is the owner's monotonic time, not a received timestamp. */
void room_sensor_service_begin(room_sensor_service *,room_mqtt_owner *,room_handoff_idf *,uint64_t now);
void room_sensor_service_finish(room_sensor_service *,room_mqtt_owner *,room_handoff_idf *,uint64_t now);
/* Cancel pending and ready handoffs before settings or bus changes/fault. */
void room_sensor_service_invalidate(room_sensor_service *,room_handoff_idf *);
#endif
