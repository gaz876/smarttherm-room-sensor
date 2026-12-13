#ifndef ROOM_NETWORK_SERVICES_H
#define ROOM_NETWORK_SERVICES_H
#include <stdbool.h>
/* Called only by Wi-Fi owner after its existing protected store initialization.
 * Services are independently opt-in and never take ownership of Wi-Fi. */
void room_network_services_prepare(void);
void room_network_services_step(bool sta);
bool room_network_clock_ready(void);
#endif
