#ifndef ROOM_SERVICE_CONFIG_H
#define ROOM_SERVICE_CONFIG_H
#include "room_wifi_secure_store.h"
/* Text blobs are stored as bytes without NUL. Do not copy secret values to
 * diagnostics or persist them in default NVS. Only the bootstrap task reads. */
bool room_service_text(room_service_secret id, char *out, size_t cap);
#endif
