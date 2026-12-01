#ifndef ROOM_BROKER_START_GATE_H
#define ROOM_BROKER_START_GATE_H
#include "room_broker_lifecycle.h"
/* Offline supervisor adapter. All calls use the same serialized owner and
 * trusted monotonic clock. Evidence is not supplied by MQTT clients. No SDK,
 * credential storage, authentication implementation or listener activation. */
typedef struct {
    uint64_t revision, policy_epoch, station_epoch;
    bool commissioned, credentials_ready, station_ready, setup_active;
} room_broker_evidence;
typedef struct {
    room_broker_lifecycle life;
    uint64_t revision, policy_epoch, station_epoch, bound_policy, bound_station;
    bool permitted;
} room_broker_start_gate;
static inline bool room_broker_gate_bound(const room_broker_start_gate *g){
    return g->permitted&&g->policy_epoch==g->bound_policy&&g->station_epoch==g->bound_station;
}
/* New observations must be strictly ordered. Any ambiguous observation
 * revokes permission; only a newer complete observation can restore it.
 * Policy and association epochs never decrease, including across zero or
 * incomplete observations. The owner must advance epochs on replacement. */
static inline bool room_broker_gate_observe(room_broker_start_gate *g,room_broker_evidence e,
    uint64_t now,uint64_t stop_deadline){
    if(!g||!room_broker_tick(&g->life,now))return false;
    bool ordered=e.revision>g->revision;
    bool epochs=ordered&&e.policy_epoch&&e.station_epoch&&
        e.policy_epoch>=g->policy_epoch&&e.station_epoch>=g->station_epoch;
    if(ordered){
        g->revision=e.revision;
        if(e.policy_epoch>g->policy_epoch)g->policy_epoch=e.policy_epoch;
        if(e.station_epoch>g->station_epoch)g->station_epoch=e.station_epoch;
    }
    g->permitted=epochs&&e.commissioned&&
        e.credentials_ready&&e.station_ready&&!e.setup_active;
    if((g->life.phase==ROOM_BROKER_STARTING||g->life.phase==ROOM_BROKER_RUNNING)&&!room_broker_gate_bound(g))
        (void)room_broker_stop(&g->life,g->life.generation,now,stop_deadline);
    return ordered&&g->life.phase!=ROOM_BROKER_QUARANTINED;
}
/* Explicit start only. A network/configuration change never starts a worker. */
static inline uint64_t room_broker_gate_start(room_broker_start_gate *g,uint64_t now,uint64_t deadline){
    if(!g)return 0;
    uint64_t gen=room_broker_start(&g->life,now,deadline,g->permitted);
    if(gen){g->bound_policy=g->policy_epoch;g->bound_station=g->station_epoch;}
    return gen;
}
static inline bool room_broker_gate_ready(room_broker_start_gate *g,uint64_t gen,uint64_t now){
    return g&&room_broker_tick(&g->life,now)&&room_broker_gate_bound(g)&&room_broker_ready(&g->life,gen,now);
}
static inline bool room_broker_gate_admit(room_broker_start_gate *g,uint64_t gen,uint64_t now){
    return g&&room_broker_tick(&g->life,now)&&room_broker_gate_bound(g)&&room_broker_admission(&g->life,gen,now);
}
/* Must be polled even in quarantine. No readiness/admission is implied. */
static inline bool room_broker_gate_should_stop(room_broker_start_gate *g,uint64_t gen,uint64_t now){
    return !g||!room_broker_tick(&g->life,now)||!gen||gen!=g->life.generation||
        !room_broker_gate_bound(g)||(g->life.phase!=ROOM_BROKER_STARTING&&g->life.phase!=ROOM_BROKER_RUNNING);
}
static inline bool room_broker_gate_stop(room_broker_start_gate *g,uint64_t gen,uint64_t now,uint64_t deadline){
    return g&&room_broker_stop(&g->life,gen,now,deadline);
}
static inline bool room_broker_gate_retired(room_broker_start_gate *g,uint64_t gen,uint64_t now,bool proven){
    if(!g||!room_broker_retired(&g->life,gen,now,proven))return false;
    g->bound_policy=0;g->bound_station=0;return true;
}
#endif
