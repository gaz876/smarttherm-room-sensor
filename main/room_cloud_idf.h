#ifndef ROOM_CLOUD_IDF_H
#define ROOM_CLOUD_IDF_H
#include "room_buderus.h"
#include <stdbool.h>
#include <stdint.h>
typedef struct { bool configured, enabled, online, held; unsigned pending; uint32_t dropped; } room_cloud_diag;
/* Start only in explicitly selected feature image; all public APIs task-context only. */
bool room_cloud_idf_start(void);
/* Authenticated owner only; NULL/NULL erases RAM configuration. Successful provision disables current opt-in. */
bool room_cloud_idf_configure(const char *url, const char *token);
bool room_cloud_idf_enable(bool on);
/* Trusted network/clock owner signal. Cloud cannot start/reconfigure Wi-Fi. */
void room_cloud_idf_link(bool sta_has_ip, bool clock_ready);
void room_cloud_idf_status(room_cloud_diag *out);
/* Authenticated, synced boiler projection. Absolute monotonic expiry; zero mask clears. */
bool room_cloud_idf_boiler(uint32_t mask,const int32_t value[ROOM_BOILER_COUNT],uint64_t expires_ms);
#endif
