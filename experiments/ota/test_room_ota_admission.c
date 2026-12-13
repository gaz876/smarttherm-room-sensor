#include "room_ota_admission.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
    room_ota_gate g={0};
    room_ota_candidate c={.authorized=true,.signer_verified=true,.same_project=true,
        .esp32c3=true,.version=2,.installed=1,.length=120,
        .active_slot=0x10000,.inactive_slot=0x120000,.inactive_capacity=1024,.expected={1u}};
    assert(!room_ota_begin(&g,&c,0)); /* no rollback in actual lab profile */
    c.rollback_enabled=true;
    c.signer_verified=false; assert(!room_ota_begin(&g,&c,0)); c.signer_verified=true;
    c.inactive_capacity=119; assert(!room_ota_begin(&g,&c,0)); c.inactive_capacity=1024;
    assert(room_ota_begin(&g,&c,5));
    assert(!room_ota_chunk(&g,6,0,121) && g.phase==ROOM_OTA_REFUSED);
    g=(room_ota_gate){0};
    assert(room_ota_begin(&g,&c,5));
    assert(!room_ota_chunk(&g,6,1,1) && g.phase==ROOM_OTA_REFUSED);
    g=(room_ota_gate){0};
    assert(room_ota_begin(&g,&c,5));
    assert(room_ota_chunk(&g,6,0,46));
    assert(!room_ota_complete(&g,7,c.expected,true,true) && g.phase==ROOM_OTA_REFUSED);
    g=(room_ota_gate){0};
    assert(room_ota_begin(&g,&c,5));
    assert(!room_ota_chunk(&g,120005,0,120));
    g=(room_ota_gate){0};
    assert(room_ota_begin(&g,&c,5));
    assert(room_ota_chunk(&g,7,0,120));
    assert(!room_ota_complete(&g,7,(uint8_t[32]){2},true,true));
    g=(room_ota_gate){0};
    assert(room_ota_begin(&g,&c,5));
    assert(room_ota_chunk(&g,7,0,40)); assert(room_ota_chunk(&g,9,40,80));
    assert(room_ota_complete(&g,12,c.expected,true,true) && g.phase==ROOM_OTA_REVIEW);
    puts("ROOM_OTA_POLICY_PASS no-slots/signature/bounds/partial/timeout/digest/review-only");
}
