#include "room_compat_policy.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define GOOD "isolated-mqtt-v1\n192.168.3.2\n192.168.4.3\n02:00:00:00:00:01\nRoom-1\nsynth-user\ndummy-fixture-123"
int main(void) {
    room_compat_policy p;
    assert(room_compat_parse(&p,GOOD,sizeof(GOOD)-1));
    assert(room_compat_binding(&p,(uint8_t[]){192,168,3,2},(uint8_t[]){2,0,0,0,0,1}));
    assert(!room_compat_binding(&p,(uint8_t[]){192,168,9,2},p.bssid));
    assert(!room_compat_binding(&p,p.address,(uint8_t[]){2,0,0,0,0,2}));
    assert(!room_compat_parse(&p,GOOD "\n",sizeof(GOOD)));
    char wrong[]=GOOD;
    char *a=strstr(wrong,"192.168.3.2");
    assert(a);a[0]='2';
    assert(!room_compat_parse(&p,wrong,sizeof(wrong)-1) && !p.password[0]);
    sht40_sample s={.temperature=21.25,.valid=true,.measured_ms=1001};
    char out[16];
    assert(room_compat_value(&s,ROOM_OK,1200,1000,0,10000,out,sizeof out));
    assert(!strcmp(out,"21250"));
    s.temperature=-1.25;
    assert(room_compat_value(&s,ROOM_OK,1200,1000,0,10000,out,sizeof out));
    assert(!strcmp(out,"-1250"));
    assert(!room_compat_value(&s,ROOM_OK,3501,1000,0,10000,out,sizeof out));
    assert(!room_compat_value(&s,ROOM_OK,1200,1001,0,10000,out,sizeof out));
    assert(!room_compat_value(&s,ROOM_OK,1200,1000,1001,10000,out,sizeof out));
    assert(!room_compat_value(&s,ROOM_IO_ERROR,1200,1000,0,10000,out,sizeof out));
    puts("ROOM_COMPAT_POLICY_PASS explicit isolation, BSSID/IP, expiry, no replay");
}
