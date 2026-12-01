#ifndef ROOM_MQTT_HANDOFF_IDF_H
#define ROOM_MQTT_HANDOFF_IDF_H
#include "room_mqtt_handoff.h"
#include "freertos/FreeRTOS.h"
/* Internal task-context only. Static lifetime, initialize once before use.
 * No external network or owner pointer; no allocation or I/O while locked.
 * The future authenticated broker must supply trusted session identities. */
typedef struct { portMUX_TYPE lock; room_handoff model; bool initialized; } room_handoff_idf;
#define ROOM_HANDOFF_IDF_INITIALIZER { .lock=portMUX_INITIALIZER_UNLOCKED }
bool room_handoff_idf_init(room_handoff_idf *,uint64_t max_ttl);
bool room_handoff_idf_open(room_handoff_idf *,uint64_t session);
void room_handoff_idf_close(room_handoff_idf *,uint64_t session);
void room_handoff_idf_invalidate(room_handoff_idf *);
bool room_handoff_idf_submit(room_handoff_idf *,uint64_t session,uint64_t deadline,const void *,size_t,room_handoff_id *);
bool room_handoff_idf_begin(room_handoff_idf *,room_handoff_id *,uint64_t *,uint8_t [ROOM_HANDOFF_REQUEST]);
bool room_handoff_idf_complete(room_handoff_idf *,room_handoff_id,uint64_t deadline,const void *,size_t);
bool room_handoff_idf_take(room_handoff_idf *,room_handoff_id,uint64_t *,uint8_t [ROOM_HANDOFF_REPLY]);
void room_handoff_idf_cancel(room_handoff_idf *,room_handoff_id);
#endif
