#ifndef ROOM_COMPAT_POLICY_H
#define ROOM_COMPAT_POLICY_H
#include "room_measure.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct {
    char controller[32], username[40], password[20];
    uint8_t address[4], peer[4], bssid[6];
} room_compat_policy;
/* One versioned, explicitly commissioned protected blob. All records distinct
 * from the external TLS client. Never pass an actual credential to logging. */
bool room_compat_parse(room_compat_policy *,const char *bytes,size_t n);
bool room_compat_binding(const room_compat_policy *,const uint8_t address[4],const uint8_t bssid[6]);
/* Offline test sample/replay gate, formatting signed integer millidegrees.
 * Current compatibility firmware does not authorize control output. */
bool room_compat_value(const sht40_sample *,room_status,uint64_t now,uint64_t session_start,
                       uint64_t previous, uint32_t interval,char *out,size_t cap);
#endif
