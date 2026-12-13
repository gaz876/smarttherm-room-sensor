#ifndef ROOM_OTA_ADMISSION_H
#define ROOM_OTA_ADMISSION_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* Offline policy model only. These trusted inputs must come from the
 * local admin session, verified manifest, and ESP-IDF—not upload headers. */
typedef struct {
    bool authorized, signer_verified, same_project, esp32c3, rollback_enabled;
    uint32_t version, installed, length, active_slot, inactive_slot, inactive_capacity;
    uint8_t expected[32];
} room_ota_candidate;
typedef enum { ROOM_OTA_IDLE, ROOM_OTA_WRITING, ROOM_OTA_REVIEW, ROOM_OTA_REFUSED } room_ota_phase;
typedef struct {
    room_ota_phase phase;
    uint32_t expected_length, received, slot;
    uint64_t deadline, last;
    uint8_t digest[32];
} room_ota_gate;
bool room_ota_begin(room_ota_gate *, const room_ota_candidate *, uint64_t now);
bool room_ota_chunk(room_ota_gate *, uint64_t now, uint32_t offset, size_t count);
bool room_ota_complete(room_ota_gate *, uint64_t now, const uint8_t actual_digest[32],
                       bool native_image_verified, bool owner_reauthenticated);
void room_ota_abort(room_ota_gate *);
#endif
