#include "room_ota_admission.h"
#include <string.h>
#define MAX_OTA_MS UINT64_C(120000)

void room_ota_abort(room_ota_gate *g) {
    if (g) *g=(room_ota_gate){.phase=ROOM_OTA_REFUSED};
}
bool room_ota_begin(room_ota_gate *g,const room_ota_candidate *c,uint64_t now) {
    if (!g || g->phase!=ROOM_OTA_IDLE || !c || !c->authorized || !c->signer_verified ||
        !c->same_project || !c->esp32c3 || !c->rollback_enabled || c->version<=c->installed ||
        !c->active_slot || !c->inactive_slot || c->active_slot==c->inactive_slot ||
        c->length<24 || c->length>c->inactive_capacity || now>UINT64_MAX-MAX_OTA_MS) return false;
    unsigned digest=0;
    for (unsigned i=0;i<32;i++) digest|=c->expected[i];
    if (!digest) return false;
    *g=(room_ota_gate){.phase=ROOM_OTA_WRITING,.expected_length=c->length,
        .slot=c->inactive_slot,.deadline=now+MAX_OTA_MS,.last=now};
    memcpy(g->digest,c->expected,32);
    return true;
}
static bool active(const room_ota_gate *g,uint64_t now) {
    return g && g->phase==ROOM_OTA_WRITING && now>=g->last && now<g->deadline &&
        g->received<=g->expected_length;
}
bool room_ota_chunk(room_ota_gate *g,uint64_t now,uint32_t offset,size_t count) {
    if (!active(g,now) || !count || offset!=g->received || count>g->expected_length-g->received) {
        room_ota_abort(g);return false;
    }
    g->last=now;
    g->received+=(uint32_t)count;
    return true;
}
bool room_ota_complete(room_ota_gate *g,uint64_t now,const uint8_t actual[32],bool sdk_ok,bool approved) {
    if (!active(g,now) || g->received!=g->expected_length || !actual || !sdk_ok || !approved) {
        room_ota_abort(g);return false;
    }
    unsigned mismatch=0;
    for (unsigned i=0;i<32;i++) mismatch|=actual[i]^g->digest[i];
    if (mismatch) {room_ota_abort(g);return false;}
    g->phase=ROOM_OTA_REVIEW; /* NOT a boot-selection or install instruction. */
    g->last=now;
    return true;
}
