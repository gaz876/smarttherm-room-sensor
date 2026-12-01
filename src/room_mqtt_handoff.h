#ifndef ROOM_MQTT_HANDOFF_H
#define ROOM_MQTT_HANDOFF_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* Bounded copy-only mailbox. Serialize every operation under one caller-owned
 * task lock and sample the monotonic clock in that serialization order.
 * Session IDs come from a trusted local owner; not from received packets.
 * A returned reply is NOT permission to publish: final transport freshness,
 * source/session and store checks remain mandatory. No I/O under the lock. */
enum { ROOM_HANDOFF_REQUEST=40, ROOM_HANDOFF_REPLY=56 };
typedef struct { uint64_t session, serial; } room_handoff_id;
typedef enum { ROOM_HANDOFF_EMPTY, ROOM_HANDOFF_QUEUED, ROOM_HANDOFF_WORKING, ROOM_HANDOFF_READY } room_handoff_phase;
typedef struct {
    uint64_t session, serial, last_now, max_ttl, deadline;
    bool open, fault;
    room_handoff_phase phase;
    uint8_t bytes[ROOM_HANDOFF_REPLY];
} room_handoff;
bool room_handoff_init(room_handoff *,uint64_t max_ttl,uint64_t now);
bool room_handoff_open(room_handoff *,uint64_t session,uint64_t now);
/* A close at or above the observed session fences delayed opens. */
void room_handoff_close(room_handoff *,uint64_t session,uint64_t now);
void room_handoff_invalidate(room_handoff *,uint64_t now);
bool room_handoff_submit(room_handoff *,uint64_t session,uint64_t now,uint64_t deadline,const void *,size_t,room_handoff_id *);
bool room_handoff_begin(room_handoff *,uint64_t now,room_handoff_id *,uint64_t *,uint8_t [ROOM_HANDOFF_REQUEST]);
bool room_handoff_complete(room_handoff *,room_handoff_id,uint64_t now,uint64_t deadline,const void *,size_t);
bool room_handoff_take(room_handoff *,room_handoff_id,uint64_t now,uint64_t *,uint8_t [ROOM_HANDOFF_REPLY]);
void room_handoff_cancel(room_handoff *,room_handoff_id,uint64_t now);
/* A taken slot is empty; check the current session/serial without requiring a slot. */
bool room_handoff_generation_current(room_handoff *,room_handoff_id,uint64_t now);
#endif
