#ifndef ROOM_COMPAT_IDF_H
#define ROOM_COMPAT_IDF_H
#include "room_compat_policy.h"
#include "room_buderus.h"
/* Network owner bootstraps once from protected configuration, then publishes
 * only live STA evidence; no Wi-Fi ownership or route change here. */
bool room_compat_start(const room_compat_policy *);
bool room_compat_configured(void);
void room_compat_link(const char *sta,const uint8_t ip[4],const uint8_t bssid[6]);
uint32_t room_compat_boiler(uint64_t now,uint64_t max_age,int32_t out[ROOM_BOILER_COUNT]);
#endif
