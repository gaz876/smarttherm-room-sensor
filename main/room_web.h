#ifndef ROOM_WEB_H
#define ROOM_WEB_H
#include <stdbool.h>
/* Bootstrapped by the protected-record owner; starts a separate low-priority
 * manager. STA name must be supplied by the Wi-Fi owner, never a request. */
bool room_web_configure(void);
void room_web_sta(const char *name);
#endif
