#include "room_broker_lifecycle.h"
#include <assert.h>
#include <stdio.h>
int main(void){
    unsigned cases=0;
    for(uint64_t base=0;base<128;base++)for(unsigned ready=0;ready<2;ready++)for(unsigned proof=0;proof<2;proof++)for(unsigned late=0;late<2;late++){
        room_broker_lifecycle s={0};
        assert(!room_broker_start(&s,base,base+10,false));
        assert(room_broker_start(&s,base,base+10,true)==1);
        assert(!room_broker_start(&s,base,base+10,true));
        assert(!room_broker_admission(&s,1,base));
        assert(!room_broker_ready(&s,2,base));
        if(ready){assert(room_broker_ready(&s,1,base+1));assert(room_broker_admission(&s,1,base+1));}
        assert(room_broker_stop(&s,1,base+2,base+8));
        assert(!room_broker_ready(&s,1,base+3));
        assert(!room_broker_admission(&s,1,base+3));
        assert(room_broker_stop(&s,1,base+3,base+99)&&s.deadline==base+8);
        assert(!room_broker_retired(&s,2,base+4,true));
        assert(room_broker_retired(&s,1,base+(late?8:7),proof)==(proof&&!late));
        if(proof&&!late){
            assert(room_broker_start(&s,base+9,base+19,true)==2);
            assert(!room_broker_retired(&s,1,base+100,true));
            assert(room_broker_ready(&s,2,base+10));
            assert(!room_broker_admission(&s,1,base+100));
            assert(room_broker_admission(&s,2,base+11));
        }else{
            assert(s.phase==ROOM_BROKER_QUARANTINED);
            assert(!room_broker_start(&s,base+10,base+20,true));
            assert(!room_broker_retired(&s,1,base+10,true));
        }
        cases++;
    }
    room_broker_lifecycle s={0};
    assert(room_broker_start(&s,1,5,true)==1);
    assert(!room_broker_ready(&s,1,5)&&s.phase==ROOM_BROKER_QUARANTINED);
    s=(room_broker_lifecycle){0};assert(room_broker_start(&s,1,5,true)==1);
    assert(room_broker_retired(&s,1,2,true));assert(s.phase==ROOM_BROKER_IDLE);
    assert(room_broker_start(&s,2,6,true)==2);assert(room_broker_ready(&s,2,3));
    assert(!room_broker_retired(&s,2,4,true)&&s.phase==ROOM_BROKER_QUARANTINED);
    s=(room_broker_lifecycle){0};assert(room_broker_start(&s,5,9,true)==1);
    assert(!room_broker_tick(&s,4)&&s.phase==ROOM_BROKER_QUARANTINED);
    s=(room_broker_lifecycle){.generation=UINT64_MAX};
    assert(!room_broker_start(&s,0,1,true)&&s.phase==ROOM_BROKER_QUARANTINED);
    s=(room_broker_lifecycle){0};assert(room_broker_start(&s,0,1,true)==1);
    assert(!room_broker_stop(&s,1,0,0)&&s.phase==ROOM_BROKER_QUARANTINED);
    printf("ROOM_BROKER_LIFECYCLE_PASS cases=%u\n",cases);return 0;
}
