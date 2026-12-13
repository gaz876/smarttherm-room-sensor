#ifndef ROOM_CLOUD_QUEUE_H
#define ROOM_CLOUD_QUEUE_H
#include "room_measure.h"

#define ROOM_CLOUD_PERIOD_MS UINT64_C(60000)
#define ROOM_CLOUD_CAPACITY 60u

/* Independent single-owner queue; use a synchronized copy of the measurement
 * snapshot. No callbacks, networking, flash, wall clock or dynamic allocation.
 * Only one bounded transport may own a copy at a time. Consumer must bind ACK
 * to boot identity plus sequence and call finish only after transport returns. */
typedef struct {
    uint64_t sequence, sampled_ms;
    int32_t temperature_mdeg, humidity_mpermille; /* 100% = 100000 */
    room_status status;
} room_cloud_record;
typedef enum { ROOM_CLOUD_ACK, ROOM_CLOUD_RETRY, ROOM_CLOUD_AUTH_HOLD } room_cloud_result;
typedef struct {
    room_cloud_record records[ROOM_CLOUD_CAPACITY];
    uint64_t next_sample, retry_after, last_ms, sequence, flight;
    uint32_t dropped;
    unsigned head, count, failures;
    bool enabled, auth_hold, flight_obsolete;
} room_cloud_queue;

void room_cloud_init(room_cloud_queue *q);
bool room_cloud_enable(room_cloud_queue *q, bool enabled, uint64_t now_ms);
bool room_cloud_capture(room_cloud_queue *q, uint64_t now_ms, room_status status, const sht40_sample *sample);
bool room_cloud_take(room_cloud_queue *q, uint64_t now_ms, bool online, room_cloud_record *out);
bool room_cloud_finish(room_cloud_queue *q, uint64_t now_ms, uint64_t sequence, room_cloud_result result, uint32_t jitter);
#endif
