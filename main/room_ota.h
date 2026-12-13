#ifndef ROOM_OTA_H
#define ROOM_OTA_H
#include "esp_err.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
typedef enum { ROOM_OTA_UPLOAD, ROOM_OTA_SELECT_BOOT, ROOM_OTA_ACCEPT_TRIAL, ROOM_OTA_REJECT_TRIAL } room_ota_op;
/* Trusted local HTTPS adapter supplies live admin session, origin/CSRF
 * and operation-specific approval. No reentry. Reader wait <= 1 second. */
typedef bool (*room_ota_auth)(void *, room_ota_op);
typedef ssize_t (*room_ota_reader)(void *, uint8_t *, size_t);
typedef struct { uint8_t digest[32]; size_t length; } room_ota_receipt;
esp_err_t room_ota_upload(size_t total,room_ota_reader reader,room_ota_auth auth,void *ctx,room_ota_receipt *out);
esp_err_t room_ota_select_boot(const room_ota_receipt *expected,room_ota_auth auth,void *ctx);
esp_err_t room_ota_confirm_trial(room_ota_auth auth,void *ctx);
esp_err_t room_ota_reject_trial(room_ota_auth auth,void *ctx);
void room_ota_health_poll(void); /* task context; does not need network */
#endif
