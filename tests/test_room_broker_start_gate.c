#include "room_broker_start_gate.h"
#include <assert.h>
#include <stdio.h>
static room_broker_evidence good(uint64_t revision){return (room_broker_evidence){revision,2,3,true,true,true,false};}
int main(void){
    unsigned cases=0;
    for(unsigned flags=0;flags<64;flags++){
        room_broker_start_gate g={0};room_broker_evidence e=good(1);
        e.commissioned=(flags&1)!=0;e.credentials_ready=(flags&2)!=0;
        e.station_ready=(flags&4)!=0;e.setup_active=(flags&8)!=0;
        if(flags&16)e.policy_epoch=0;
        if(flags&32)e.station_epoch=0;
        assert(room_broker_gate_observe(&g,e,1,10));
        assert((room_broker_gate_start(&g,2,10)!=0)==(flags==7));cases++;
    }
    for(unsigned change=0;change<8;change++)for(unsigned ready=0;ready<2;ready++){
        room_broker_start_gate g={0};room_broker_evidence e=good(1);
        assert(!room_broker_gate_start(&g,0,10));
        assert(room_broker_gate_observe(&g,e,1,10));
        assert(room_broker_gate_start(&g,2,10)==1);
        assert(!room_broker_gate_admit(&g,1,2));
        assert(!room_broker_gate_should_stop(&g,1,2));
        if(ready){assert(room_broker_gate_ready(&g,1,3));assert(room_broker_gate_admit(&g,1,3));}
        e.revision=2;
        switch(change){case 0:e.commissioned=false;break;case 1:e.credentials_ready=false;break;
        case 2:e.station_ready=false;break;case 3:e.setup_active=true;break;
        case 4:e.policy_epoch++;break;case 5:e.station_epoch++;break;
        case 6:e.revision=1;break;case 7:e.station_epoch=0;break;}
        assert(room_broker_gate_observe(&g,e,4,12)==(change!=6));
        assert(g.life.phase==ROOM_BROKER_STOPPING&&g.life.deadline==12);
        assert(!room_broker_gate_ready(&g,1,4)&&!room_broker_gate_admit(&g,1,4));
        assert(room_broker_gate_should_stop(&g,1,4));
        e=good(3);if(change==4)e.policy_epoch++;if(change==5)e.station_epoch++;
        assert(room_broker_gate_observe(&g,e,5,50));
        assert(!room_broker_gate_start(&g,5,50)&&!room_broker_gate_admit(&g,1,5));
        assert(room_broker_gate_stop(&g,1,5,50)&&g.life.deadline==12);
        assert(!room_broker_gate_retired(&g,2,6,true));
        assert(room_broker_gate_retired(&g,1,6,true));
        assert(room_broker_gate_start(&g,7,10)==2);
        assert(!room_broker_gate_ready(&g,1,7));
        assert(room_broker_gate_ready(&g,2,7)&&room_broker_gate_admit(&g,2,7));
        assert(!room_broker_gate_admit(&g,1,7));cases++;
    }
    for(unsigned fault=0;fault<4;fault++){
        room_broker_start_gate g={0};assert(room_broker_gate_observe(&g,good(1),1,10));
        assert(room_broker_gate_start(&g,2,10)==1);
        if(fault==0){assert(!room_broker_gate_ready(&g,1,10));}
        if(fault==1){assert(room_broker_gate_ready(&g,1,3));assert(!room_broker_gate_admit(&g,1,2));}
        if(fault==2){assert(!room_broker_gate_retired(&g,1,3,false));}
        if(fault==3){room_broker_evidence e=good(2);e.station_ready=false;
            assert(!room_broker_gate_observe(&g,e,3,3));}
        assert(g.life.phase==ROOM_BROKER_QUARANTINED);
        assert(room_broker_gate_should_stop(&g,1,11));
        assert(!room_broker_gate_observe(&g,good(3),11,20));
        assert(!room_broker_gate_start(&g,11,20));cases++;
    }
    room_broker_start_gate g={0};assert(room_broker_gate_observe(&g,good(1),1,10));
    assert(room_broker_gate_start(&g,2,10)==1);assert(room_broker_gate_ready(&g,1,3));
    assert(room_broker_gate_observe(&g,good(2),4,10));assert(room_broker_gate_admit(&g,1,4));
    assert(room_broker_gate_stop(&g,1,5,8));assert(room_broker_gate_should_stop(&g,1,8));
    assert(!room_broker_gate_retired(&g,1,8,true));assert(g.life.phase==ROOM_BROKER_QUARANTINED);cases++;
    for(unsigned which=0;which<2;which++){
        room_broker_start_gate h={0};room_broker_evidence e=good(1);
        if(which)e.station_epoch++;else e.policy_epoch++;
        assert(room_broker_gate_observe(&h,e,1,10));
        assert(room_broker_gate_start(&h,2,10)==1&&room_broker_gate_ready(&h,1,3));
        assert(room_broker_gate_observe(&h,good(2),4,10));
        assert(!room_broker_gate_admit(&h,1,4)&&h.life.phase==ROOM_BROKER_STOPPING);
        assert(room_broker_gate_retired(&h,1,5,true));
        room_broker_evidence missing={.revision=3};
        assert(room_broker_gate_observe(&h,missing,6,10));
        assert(room_broker_gate_observe(&h,good(4),7,10));
        assert(!room_broker_gate_start(&h,7,10));
        e.revision=5;assert(room_broker_gate_observe(&h,e,8,10));
        assert(room_broker_gate_start(&h,8,10)==2);cases++;
    }
    printf("BROKER_START_GATE_PASS cases=%u\n",cases);return 0;
}
