#include "room_buderus.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define FEED(s,t,p,r) room_buderus_feed(&b,(s),100,"aha/Lab/Lab_" t,sizeof("aha/Lab/Lab_" t)-1,p,sizeof(p)-1,(r))
int main(void) {
    room_buderus b={0}; int32_t out[ROOM_BOILER_COUNT];
    assert(!room_buderus_bind(&b,"bad/#",1,100));
    assert(room_buderus_bind(&b,"Lab",1,100));
    assert(!FEED(1,"BoilerT/avty_t","online",true));
    assert(!FEED(1,"BoilerT/stat_t","22.100",false));
    assert(FEED(1,"BoilerT/avty_t","online",false));
    assert(!FEED(1,"BoilerT/stat_t","22.100",true));
    assert(!FEED(1,"BoilerT/cmd_t","22.100",false));
    assert(FEED(1,"BoilerT/stat_t","42.012",false));
    assert(FEED(1,"Flame/avty_t","online",false));
    assert(FEED(1,"Flame/stat_t","OFF",false));
    assert(room_buderus_read(&b,101,2,out)==((1u<<ROOM_FLOW)|(1u<<ROOM_FLAME)));
    assert(out[ROOM_FLOW]==42012 && out[ROOM_FLAME]==0);
    assert(room_buderus_read(&b,102,2,out)==0);
    assert(!FEED(1,"BoilerT/stat_t","23e1",false));
    assert(room_buderus_read(&b,100,2,out)==(1u<<ROOM_FLAME));
    assert(FEED(1,"Flame/avty_t","offline",true));
    assert(room_buderus_read(&b,100,2,out)==0);
    assert(room_buderus_clear(&b,1));
    assert(room_buderus_bind(&b,"Lab",2,100));
    assert(!FEED(1,"BoilerT/avty_t","online",false));
    assert(!room_buderus_clear(&b,1));
    assert(FEED(2,"RetT/avty_t","online",false));
    assert(FEED(2,"RetT/stat_t","-1.25",false));
    assert(!FEED(2,"RetT/stat_t","123456789012345",false));
    assert(!room_buderus_read(&b,100,2,out));
    assert(FEED(2,"RetT/stat_t","-1.25",false));
    assert(FEED(2,"Modulation/avty_t","online",false));
    assert(!FEED(2,"Modulation/stat_t","100.001",false));
    assert(room_buderus_read(&b,100,2,out)==(1u<<ROOM_RETURN) && out[ROOM_RETURN]==-1250);
    puts("ROOM_BUDERUS_PASS source-topic/retained/expiry/availability/session/read-only");
}
