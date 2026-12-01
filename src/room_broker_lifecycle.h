#ifndef ROOM_BROKER_LIFECYCLE_H
#define ROOM_BROKER_LIFECYCLE_H
#include <stdbool.h>
#include <stdint.h>
/* Offline lifecycle contract. One serialized owner; sample monotonic time
 * inside the serialization boundary. No SDK call or network I/O here.
 * Do not reset storage while a worker or callback might still exist. */
typedef enum { ROOM_BROKER_IDLE, ROOM_BROKER_STARTING, ROOM_BROKER_RUNNING,
    ROOM_BROKER_STOPPING, ROOM_BROKER_QUARANTINED } room_broker_phase;
typedef struct {
    uint64_t generation, last, deadline;
    room_broker_phase phase;
} room_broker_lifecycle;
static inline bool room_broker_tick(room_broker_lifecycle *s,uint64_t now){
    if(!s||s->phase==ROOM_BROKER_QUARANTINED)return false;
    if(now<s->last||((s->phase==ROOM_BROKER_STARTING||s->phase==ROOM_BROKER_STOPPING)&&now>=s->deadline)){
        s->phase=ROOM_BROKER_QUARANTINED;return false;
    }
    s->last=now;return true;
}
/* Caller has verified commissioning, network and configuration readiness.
 * Reserve before creating worker; never start twice or reuse a generation. */
static inline uint64_t room_broker_start(room_broker_lifecycle *s,uint64_t now,uint64_t deadline,bool permitted){
    if(!room_broker_tick(s,now)||s->phase!=ROOM_BROKER_IDLE||!permitted||deadline<=now)return 0;
    if(s->generation==UINT64_MAX){s->phase=ROOM_BROKER_QUARANTINED;return 0;}
    s->deadline=deadline;s->phase=ROOM_BROKER_STARTING;return ++s->generation;
}
/* Trusted notification after backend startup, not task creation alone. */
static inline bool room_broker_ready(room_broker_lifecycle *s,uint64_t gen,uint64_t now){
    if(!s||!gen||gen!=s->generation||!room_broker_tick(s,now)||s->phase!=ROOM_BROKER_STARTING)return false;
    s->phase=ROOM_BROKER_RUNNING;s->deadline=0;return true;
}
/* Revoke admission first. Repeated stop never extends the original bound. */
static inline bool room_broker_stop(room_broker_lifecycle *s,uint64_t gen,uint64_t now,uint64_t deadline){
    if(!s||!gen||gen!=s->generation||!room_broker_tick(s,now))return false;
    if(s->phase==ROOM_BROKER_STOPPING)return true;
    if(s->phase!=ROOM_BROKER_STARTING&&s->phase!=ROOM_BROKER_RUNNING)return false;
    if(deadline<=now){s->phase=ROOM_BROKER_QUARANTINED;return false;}
    s->phase=ROOM_BROKER_STOPPING;s->deadline=deadline;return true;
}
static inline bool room_broker_admission(room_broker_lifecycle *s,uint64_t gen,uint64_t now){
    return s&&gen&&gen==s->generation&&room_broker_tick(s,now)&&s->phase==ROOM_BROKER_RUNNING;
}
/* True means worker returned AND callback/resource retirement is proven,
 * or creation provably failed without resources. Not a mere stop request.
 * Unexpected exit from RUNNING quarantines; no automatic recovery here. */
static inline bool room_broker_retired(room_broker_lifecycle *s,uint64_t gen,uint64_t now,bool proven){
    if(!s||!gen||gen!=s->generation||!room_broker_tick(s,now)||s->phase==ROOM_BROKER_IDLE)return false;
    if(!proven||s->phase==ROOM_BROKER_RUNNING){s->phase=ROOM_BROKER_QUARANTINED;return false;}
    s->phase=ROOM_BROKER_IDLE;s->deadline=0;return true;
}
#endif
