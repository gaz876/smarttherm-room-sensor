#ifndef ROOM_MQTT_BOOT_LEASE_H
#define ROOM_MQTT_BOOT_LEASE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* Experimental single-owner code. Storage must be exclusive, durable and
 * non-rollback; missing state is NOT permission to provision it. */
enum { ROOM_BOOT_RECORD_SIZE=16 };
typedef struct {
    void *ctx;
    bool (*read)(void *,uint8_t *,size_t *);
    bool (*commit)(void *,const uint8_t *,size_t);
} room_boot_store;
/* Record encoder for explicit provisioning (zero) and storage implementation. */
void room_boot_record(uint64_t,uint8_t [ROOM_BOOT_RECORD_SIZE]);
/* Call once before admitting any session; output zero on any failure.
 * Do not retry a failed reservation in the same startup. */
bool room_boot_reserve(const room_boot_store *,uint64_t *);
typedef struct {uint64_t receiver_boot,sensor_boot,association;} room_lease_link;
typedef struct {room_lease_link link;uint64_t ticket;} room_lease_request;
typedef struct {room_lease_request request;uint64_t acquisition;} room_lease_sample;
typedef struct {
    room_lease_link link;
    uint64_t boot,association,ticket,deadline,last_now,last_acquisition,max_ttl;
    bool active,pending,valid,fault;
} room_receiver_lease;
/* Local epoch must come from successful durable reservation. Peer epoch and
 * channel binding must be authenticated by transport; no wire parser here. */
bool room_lease_init(room_receiver_lease *,uint64_t,uint64_t,uint64_t);
bool room_lease_bind(room_receiver_lease *,uint64_t,uint64_t,room_lease_link *);
void room_lease_disconnect(room_receiver_lease *,room_lease_link,uint64_t);
bool room_lease_issue(room_receiver_lease *,uint64_t,uint64_t,room_lease_request *);
bool room_lease_accept(room_receiver_lease *,uint64_t,room_lease_link,room_lease_sample);
bool room_lease_usable(room_receiver_lease *,uint64_t,room_lease_link);
#endif
