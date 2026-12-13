#include "room_cloud_queue.h"
#include <math.h>

static uint64_t after(uint64_t a, uint64_t b) {
    return a>UINT64_MAX-b ? UINT64_MAX : a+b;
}
static bool clock_seen(room_cloud_queue *q, uint64_t now) {
    if (!q || now<q->last_ms || now==UINT64_MAX) return false;
    q->last_ms=now;
    return true;
}
void room_cloud_init(room_cloud_queue *q) {
    if (q) *q=(room_cloud_queue){0};
}
bool room_cloud_enable(room_cloud_queue *q, bool enabled, uint64_t now) {
    if (!clock_seen(q,now)) return false;
    if (enabled==q->enabled) return true;
    q->enabled=enabled;
    q->head=q->count=q->failures=0;
    q->auth_hold=false;
    q->next_sample=q->retry_after=now;
    /* In-flight ownership survives disable/enable until the worker returns.
     * Its sequence cannot match a new head, so old ACKs cannot delete it. */
    if (!enabled) {
        q->flight_obsolete=q->flight!=0;
        for (unsigned i=0;i<ROOM_CLOUD_CAPACITY;i++) q->records[i]=(room_cloud_record){0};
    }
    return true;
}
bool room_cloud_capture(room_cloud_queue *q, uint64_t now, room_status s, const sht40_sample *sample) {
    if (!clock_seen(q,now) || !q->enabled || now<q->next_sample || q->sequence==UINT64_MAX) return false;
    const uint64_t phase=(now-q->next_sample)%ROOM_CLOUD_PERIOD_MS;
    q->next_sample=after(now,ROOM_CLOUD_PERIOD_MS-phase);
    room_cloud_record rec={.sequence=++q->sequence,.sampled_ms=now,.status=s};
    if (s==ROOM_OK && sample && sample->valid && sample->measured_ms<=now && isfinite(sample->temperature) && isfinite(sample->humidity) &&
        sample->temperature>=-55 && sample->temperature<=140 && sample->humidity>=0 && sample->humidity<=100) {
        rec.temperature_mdeg=(int32_t)lround(sample->temperature*1000);
        rec.humidity_mpermille=(int32_t)lround(sample->humidity*1000);
    } else if (s==ROOM_OK || s<ROOM_NOT_READY || s>ROOM_STALE) rec.status=ROOM_INVALID;
    if (q->count==ROOM_CLOUD_CAPACITY) {
        q->head=(q->head+1u)%ROOM_CLOUD_CAPACITY;
        q->count--;
        if (q->dropped<UINT32_MAX) q->dropped++;
    }
    q->records[(q->head+q->count)%ROOM_CLOUD_CAPACITY]=rec;
    q->count++;
    return true;
}
bool room_cloud_take(room_cloud_queue *q, uint64_t now, bool online, room_cloud_record *out) {
    if (!clock_seen(q,now) || !out || !q->enabled || !online || q->auth_hold ||
        q->flight || !q->count || now<q->retry_after) return false;
    *out=q->records[q->head];
    q->flight=out->sequence;
    q->flight_obsolete=false;
    return true;
}
bool room_cloud_finish(room_cloud_queue *q, uint64_t now, uint64_t seq, room_cloud_result result, uint32_t jitter) {
    if (!clock_seen(q,now) || !seq || seq!=q->flight ||
        result<ROOM_CLOUD_ACK || result>ROOM_CLOUD_AUTH_HOLD) return false;
    const bool obsolete=q->flight_obsolete;
    q->flight=0;
    q->flight_obsolete=false;
    if (!q->enabled || obsolete) return true;
    if (result==ROOM_CLOUD_ACK) {
        if (q->count && q->records[q->head].sequence==seq) {
            q->records[q->head]=(room_cloud_record){0};
            q->head=(q->head+1u)%ROOM_CLOUD_CAPACITY;
            q->count--;
        }
        q->failures=0;
        q->retry_after=after(now,1000); /* bounded backlog drain */
    } else if (result==ROOM_CLOUD_AUTH_HOLD) {
        q->auth_hold=true; /* explicit OFF/ON after correction */
    } else {
        const uint64_t delay=UINT64_C(5000)<<q->failures;
        if (q->failures<6) q->failures++;
        q->retry_after=after(now,delay+jitter%1000u);
    }
    return true;
}
