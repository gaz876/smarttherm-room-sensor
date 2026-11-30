#ifndef ROOM_MQTT_OWNER_H
#define ROOM_MQTT_OWNER_H
#include "room_mqtt_sample.h"
/* Experimental owner-only adapter. All operations must run in the same task.
 * The association identifier is supplied by a trusted transport, not by a peer.
 * No authentication, boot identity persistence, synchronization or wire format. */
typedef struct {
    uint64_t association, ticket, settings, acquisition;
} room_owner_id;
typedef struct {
    room_owner_id id;
    uint64_t deadline;
    room_mqtt_sample sample;
} room_owner_result;
typedef struct {
    room_measure measure;
    uint64_t settings, acquisition, association, ticket, last_now;
    uint64_t received, deadline, baseline_acquisition;
    bool pending, ready, taken, claimed, fault, connected;
    room_owner_result result;
} room_mqtt_owner;
void room_owner_init(room_mqtt_owner *);
bool room_owner_bind(room_mqtt_owner *, uint64_t association, uint64_t now);
void room_owner_disconnect(room_mqtt_owner *, uint64_t association, uint64_t now);
bool room_owner_configure(room_mqtt_owner *,uint32_t interval,double correction,uint64_t now);
bool room_owner_request(room_mqtt_owner *,uint64_t association,uint64_t ticket,uint64_t now,uint64_t ttl);
/* Reset the physical measurement model after bus recreation without resetting
 * boot-local identities or settings. Cancel all pending/captured results. */
bool room_owner_recover(room_mqtt_owner *,uint64_t now);
/* Return true for a conversion attempt, including an unsuccessful one. */
bool room_owner_poll(room_mqtt_owner *,const room_bus *);
bool room_owner_take(room_mqtt_owner *,uint64_t association,uint64_t ticket,uint64_t now,room_owner_result *);
/* Recheck a copied result immediately before handoff; not a receiver-side lease. */
bool room_owner_current(room_mqtt_owner *,const room_owner_result *,uint64_t now);
/* One owner-side handoff authorization per taken result. Not proof of TCP delivery. */
bool room_owner_claim(room_mqtt_owner *,const room_owner_result *,uint64_t now);
#endif
