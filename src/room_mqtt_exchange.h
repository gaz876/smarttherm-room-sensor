#ifndef ROOM_MQTT_EXCHANGE_H
#define ROOM_MQTT_EXCHANGE_H
#include "room_mqtt_boot_lease.h"
#include "room_mqtt_owner.h"
/* Qualification-only versioned envelope, NOT the legacy SmartTherm topic.
 * Trusted link and source session are supplied by authenticated transport.
 * Receiver TTL is local, never accepted from the wire. No heating output. */
enum { ROOM_EXCHANGE_REQUEST_SIZE=40, ROOM_EXCHANGE_REPLY_SIZE=56 };
typedef struct {
    room_receiver_lease lease;
    int32_t temperature_milli;
} room_exchange_receiver;
bool room_exchange_issue(room_exchange_receiver *,uint64_t,uint64_t,uint8_t [ROOM_EXCHANGE_REQUEST_SIZE]);
bool room_exchange_begin(room_mqtt_owner *,room_lease_link,uint64_t,uint64_t,uint64_t,
    const void *,size_t,room_lease_request *);
/* Encode only the current measured result; does not consume the broker's
 * one-shot capture authorization. The caller must still use the store gate. */
bool room_exchange_reply(room_mqtt_owner *,room_lease_link,uint64_t,room_lease_request,
    const room_owner_result *,uint64_t,uint8_t [ROOM_EXCHANGE_REPLY_SIZE]);
bool room_exchange_receive(room_exchange_receiver *,uint64_t,room_lease_link,const void *,size_t);
bool room_exchange_temperature(room_exchange_receiver *,uint64_t,room_lease_link,int32_t *);
#endif
