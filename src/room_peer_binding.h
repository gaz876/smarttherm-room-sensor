#ifndef ROOM_PEER_BINDING_H
#define ROOM_PEER_BINDING_H
#include "room_mqtt_boot_lease.h"
/* Qualification-only single-owner mapping. Each role has its own reserved
 * boot epoch and locally allocated connection generation. All connect inputs
 * must originate in the authenticated session owner, not a decoded packet.
 * Exactly one configured peer per role; high-water marks are RAM-only. */
typedef struct {
    room_receiver_lease lease;
    uint64_t generation,peer_high;
} room_peer_receiver;
typedef struct {
    uint64_t boot,generation,peer_high,association_high;
    room_lease_link link;
    bool active;
} room_peer_sensor;
bool room_peer_receiver_init(room_peer_receiver *,uint64_t,uint64_t,uint64_t);
bool room_peer_receiver_connect(room_peer_receiver *,uint64_t,uint64_t,uint64_t,uint64_t,room_lease_link *);
void room_peer_receiver_disconnect(room_peer_receiver *,uint64_t,uint64_t,uint64_t);
bool room_peer_receiver_link(const room_peer_receiver *,uint64_t,uint64_t,room_lease_link *);
bool room_peer_sensor_init(room_peer_sensor *,uint64_t);
bool room_peer_sensor_connect(room_peer_sensor *,uint64_t,uint64_t,uint64_t,room_lease_link);
void room_peer_sensor_disconnect(room_peer_sensor *,uint64_t,uint64_t);
bool room_peer_sensor_link(const room_peer_sensor *,uint64_t,uint64_t,room_lease_link *);
#endif
