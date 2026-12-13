#ifndef ROOM_WIRE_H
#define ROOM_WIRE_H
#include "room_cloud_queue.h"
#include "room_buderus.h"
/* Success returns byte count without NUL. Failure returns 0. No I/O.
 * boot_id is synthetic in lab; eventual real boot IDs must come from the
 * platform CSPRNG. No endpoint, credentials, actual transport or clocks. */
size_t room_wire(const room_cloud_record *,const char *boot_id,uint32_t boiler_mask,
                 const int32_t boiler[ROOM_BOILER_COUNT],char *out,size_t cap);
#endif
