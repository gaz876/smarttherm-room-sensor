#include "room_broker_station_owner.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
    room_broker_station_owner owner;
    uint64_t now;
    unsigned reads,writes,stops,starts,setups;
    bool fail_write,fail_stop;
    uint8_t record[ROOM_BOOT_RECORD_SIZE];
} fixture;
static uint64_t clock_ms(void *p){return ((fixture*)p)->now;}
static bool read_boot(void *p,uint8_t *b,size_t *n){fixture *f=p;f->reads++;if(*n!=sizeof f->record)return false;memcpy(b,f->record,*n);return true;}
static bool write_boot(void *p,const uint8_t *b,size_t n){fixture *f=p;f->writes++;if(f->fail_write||n!=sizeof f->record)return false;memcpy(f->record,b,n);return true;}
static bool stop_wifi(void *p){fixture *f=p;assert(!f->owner.gate.permitted);f->stops++;return !f->fail_stop;}
static bool start_wifi(void *p,uint64_t gen){fixture *f=p;assert(gen&&!f->owner.gate.permitted);f->starts++;return true;}
static bool setup_wifi(void *p,uint64_t gen){fixture *f=p;assert(gen&&!f->owner.gate.permitted);f->setups++;return true;}
static bool init(fixture *f){room_boot_store store={f,read_boot,write_boot};room_wifi_transport io={f,stop_wifi,start_wifi,setup_wifi};return room_station_init(&f->owner,io,ROOM_WIFI_PROFILE_VALID,false,&store,clock_ms,f,100);}
static void step(fixture *f,room_wifi_event_kind kind,uint64_t gen,bool manual){room_station_step(&f->owner,manual,true,(room_wifi_event){kind,gen});}
static uint64_t start_broker(fixture *f){return room_broker_gate_start(&f->owner.gate,f->now,f->now+50);}
static void retire(fixture *f,uint64_t gen){assert(room_broker_gate_retired(&f->owner.gate,gen,f->now,true));}
int main(void){
    fixture f={0};room_boot_record(7,f.record);assert(init(&f));assert(f.owner.boot==8&&f.reads==2&&f.writes==1);assert(!init(&f)&&f.writes==1);
    assert(room_station_credentials(&f.owner,1,true));assert(!start_broker(&f));
    step(&f,WIFI_EVENT_NONE,0,false);assert(f.starts==1&&f.owner.wifi.active==1);
    step(&f,WIFI_EVENT_IP,99,false);assert(!start_broker(&f));
    step(&f,WIFI_EVENT_IP,1,false);uint64_t a=start_broker(&f);assert(a&&room_broker_gate_ready(&f.owner.gate,a,f.now));
    f.now++;step(&f,WIFI_EVENT_NONE,0,false);assert(!room_broker_gate_admit(&f.owner.gate,a,f.now));assert(f.owner.gate.life.phase==ROOM_BROKER_STOPPING);
    assert(room_station_credentials(&f.owner,1,true));assert(!f.owner.gate.permitted);retire(&f,a);assert(!start_broker(&f));
    step(&f,WIFI_EVENT_IP,1,false);a=start_broker(&f);assert(a&&room_broker_gate_ready(&f.owner.gate,a,f.now));
    f.now++;assert(!room_station_credentials(&f.owner,1,false));assert(!room_station_credentials(&f.owner,1,true));assert(!room_station_credentials(&f.owner,0,true));assert(!f.owner.gate.permitted);retire(&f,a);
    assert(room_station_credentials(&f.owner,2,true));a=start_broker(&f);assert(a&&room_broker_gate_ready(&f.owner.gate,a,f.now));
    f.fail_stop=true;f.now++;step(&f,WIFI_EVENT_LOST,1,false);assert(f.stops==1&&!f.owner.wifi.active&&!f.owner.gate.permitted);assert(!room_broker_gate_admit(&f.owner.gate,a,f.now));uint64_t bound=f.owner.gate.life.deadline;
    f.now++;step(&f,WIFI_EVENT_IP,1,false);assert(!f.owner.gate.permitted&&f.owner.gate.life.deadline==bound);retire(&f,a);
    f.fail_stop=false;f.now+=1000;step(&f,WIFI_EVENT_NONE,0,false);assert(f.owner.wifi.active==2&&f.starts==2);
    step(&f,WIFI_EVENT_IP,1,false);assert(!start_broker(&f));step(&f,WIFI_EVENT_IP,2,false);a=start_broker(&f);assert(a);
    f.now++;step(&f,WIFI_EVENT_IP,2,true);assert(f.setups==1&&!f.owner.gate.permitted);assert(f.owner.gate.life.phase==ROOM_BROKER_STOPPING);retire(&f,a);
    assert(!start_broker(&f));
    fixture bad={.fail_write=true};room_boot_record(3,bad.record);assert(init(&bad));assert(!bad.owner.boot&&bad.writes==1);assert(!init(&bad));
    assert(!room_station_credentials(&bad.owner,1,true));step(&bad,WIFI_EVENT_NONE,0,false);step(&bad,WIFI_EVENT_IP,1,false);assert(bad.starts==1&&!start_broker(&bad));
    fixture corrupt={0};assert(init(&corrupt));assert(!corrupt.owner.boot&&!corrupt.writes);
    fixture clock={0};room_boot_record(0,clock.record);clock.now=10;assert(init(&clock));assert(room_station_credentials(&clock.owner,1,true));step(&clock,WIFI_EVENT_NONE,0,false);step(&clock,WIFI_EVENT_IP,1,false);a=start_broker(&clock);assert(a);clock.now=9;step(&clock,WIFI_EVENT_IP,1,false);assert(!room_broker_gate_admit(&clock.owner.gate,a,clock.now)&&clock.owner.gate.life.phase==ROOM_BROKER_QUARANTINED);
    puts("ROOM_BROKER_STATION_OWNER_PASS");return 0;
}
