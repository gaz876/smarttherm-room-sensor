#ifndef ROOM_BROKER_STATION_OWNER_H
#define ROOM_BROKER_STATION_OWNER_H
#include "room_broker_start_gate.h"
#include "room_mqtt_boot_lease.h"
#include "room_wifi_owner.h"
/* Experimental single serialized owner. Never call from an SDK callback.
 * Credentials are attested by a trusted protected provider, not Wi-Fi or MQTT
 * clients. The caller must revoke before changing that provider or its keys.
 * Storage must satisfy the non-rollback boot-store contract. */
typedef struct {
    room_broker_start_gate gate;
    room_wifi_owner wifi;
    room_wifi_transport downstream;
    void *clock_ctx;
    uint64_t (*clock_ms)(void *);
    uint64_t boot, revision, credential_epoch, stop_budget;
    bool attempted, initialized, credential_ready, station_live;
} room_broker_station_owner;
static inline bool room_station_publish(room_broker_station_owner *o,bool live){
    o->station_live=live;
    if(!o->clock_ms||o->revision==UINT64_MAX){
        o->gate.permitted=false;o->gate.life.phase=ROOM_BROKER_QUARANTINED;return false;
    }
    uint64_t now=o->clock_ms(o->clock_ctx);
    uint64_t deadline=o->stop_budget>UINT64_MAX-now?UINT64_MAX:now+o->stop_budget;
    room_broker_evidence e={.revision=++o->revision,.policy_epoch=o->credential_epoch,
        .station_epoch=o->wifi.generation,.commissioned=o->boot!=0,
        .credentials_ready=o->credential_ready,.station_ready=live,
        .setup_active=o->wifi.policy.state==ROOM_WIFI_SETUP||o->wifi.pending_setup};
    bool ok=room_broker_gate_observe(&o->gate,e,now,deadline);
    if(!ok)o->gate.permitted=false;
    return ok;
}
static inline bool room_station_stop(void *ctx){
    room_broker_station_owner *o=ctx;
    (void)room_station_publish(o,false); /* revoke BEFORE touching transport */
    return o->downstream.stop(o->downstream.ctx);
}
static inline bool room_station_start(void *ctx,uint64_t gen){
    room_broker_station_owner *o=ctx;
    (void)room_station_publish(o,false);
    return o->downstream.station(o->downstream.ctx,gen);
}
static inline bool room_station_setup(void *ctx,uint64_t gen){
    room_broker_station_owner *o=ctx;
    (void)room_station_publish(o,false);
    return o->downstream.setup(o->downstream.ctx,gen);
}
/* Zero-initialized storage with boot lifetime. Exactly one reservation attempt;
 * failure disables MQTT but does not stop local Wi-Fi/measurement operation. */
static inline bool room_station_init(room_broker_station_owner *o,room_wifi_transport io,
    room_wifi_profile profile,bool setup_ready,const room_boot_store *store,
    uint64_t (*clock_ms)(void *),void *clock_ctx,uint64_t stop_budget){
    if(!o||o->attempted)return false;
    o->attempted=true;
    if(!io.stop||!io.station||!io.setup||!clock_ms||!stop_budget)return false;
    o->downstream=io;o->clock_ms=clock_ms;o->clock_ctx=clock_ctx;o->stop_budget=stop_budget;
    (void)room_boot_reserve(store,&o->boot);
    room_wifi_transport wrapped={o,room_station_stop,room_station_start,room_station_setup};
    wifi_owner_init(&o->wifi,wrapped,profile,clock_ms(clock_ctx),setup_ready);
    o->initialized=true;
    (void)room_station_publish(o,false);
    return true;
}
static inline bool room_station_live(const room_broker_station_owner *o){
    return !o->wifi.exhausted&&!o->wifi.pending_setup&&o->wifi.dirty&&
        o->wifi.active==o->wifi.generation&&wifi_owner_online(&o->wifi)&&
        o->wifi.policy.profile==ROOM_WIFI_PROFILE_VALID;
}
/* No ready assertion with the same epoch after revocation. A newer epoch is
 * required for replacement; stale or ambiguous evidence revokes immediately. */
static inline bool room_station_credentials(room_broker_station_owner *o,uint64_t epoch,bool ready){
    if(!o||!o->initialized)return false;
    bool accepted=ready&&epoch&&(epoch>o->credential_epoch||
        (epoch==o->credential_epoch&&o->credential_ready));
    if(epoch>o->credential_epoch)o->credential_epoch=epoch;
    o->credential_ready=accepted;
    bool observed=room_station_publish(o,o->station_live&&room_station_live(o));
    return accepted&&observed&&o->boot!=0;
}
/* The SDK adapter must supply live link/IP observations bound to the producer
 * generation. A missing current observation revokes MQTT, even when Wi-Fi's
 * policy still reports ONLINE. A stale event cannot establish readiness. */
static inline void room_station_step(room_broker_station_owner *o,bool manual,bool setup_ready,room_wifi_event event){
    if(!o||!o->initialized)return;
    bool live=event.kind==WIFI_EVENT_IP&&event.generation&&event.generation==o->wifi.active;
    if(!live||manual)(void)room_station_publish(o,false);
    wifi_owner_step(&o->wifi,o->clock_ms(o->clock_ctx),manual,setup_ready,event);
    live=live&&!manual&&event.generation==o->wifi.active&&room_station_live(o);
    (void)room_station_publish(o,live);
}
#endif
