#ifndef ROOM_ADMIN_POLICY_H
#define ROOM_ADMIN_POLICY_H
#include "room_settings.h"
#include <stdbool.h>
#include <stddef.h>
bool room_admin_origin(const char *origin);
bool room_admin_host(const char *origin, const char *host);
bool room_admin_post(const char *origin, const char *host, const char *from, const char *proof);
bool room_admin_settings(const char *input, size_t n, room_settings *out);
#endif
