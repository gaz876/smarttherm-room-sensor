#ifndef ROOM_BUDERUS_H
#define ROOM_BUDERUS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
enum { ROOM_FLOW, ROOM_RETURN, ROOM_MODULATION, ROOM_FLAME, ROOM_CH, ROOM_BOILER_COUNT };
typedef struct { int32_t value; uint64_t seen_ms; bool available, known; } room_boiler_field;
typedef struct { char id[33]; room_boiler_field f[ROOM_BOILER_COUNT]; uint64_t session, last_ms; bool bound,shared,ot_known,ot_on; } room_buderus;
/* Single owner. Bind only AFTER broker authentication and authorization of the
 * producing connection. Generations are nonzero and strictly increasing.
 * Pass complete MQTT frames and the broker's replay flag. Not a publisher. */
bool room_buderus_bind(room_buderus *, const char *id, uint64_t session, uint64_t now);
bool room_buderus_clear(room_buderus *, uint64_t session);
bool room_buderus_feed(room_buderus *, uint64_t session, uint64_t now,
    const char *topic, size_t topic_len, const char *payload, size_t len, bool replay);
/* Temperature in m°C; modulation in milli-percent; flags 0/1. Returns only
 * known and eligible fields in mask; absent slots are zero with mask clear. */
uint32_t room_buderus_read(const room_buderus *, uint64_t now, uint64_t max_age_ms,
                           int32_t out[ROOM_BOILER_COUNT]);
#endif
