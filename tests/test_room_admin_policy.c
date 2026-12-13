#include "room_admin_policy.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define FORM(s) room_admin_settings((s),sizeof(s)-1,&v)
int main(void) {
    const char *o="https://room.example.invalid";
    assert(room_admin_origin(o));
    assert(!room_admin_origin("http://room.example.invalid"));
    assert(!room_admin_origin("https://-a.example.invalid"));
    assert(!room_admin_origin("https://room.invalid:443"));
    assert(!room_admin_origin("https://room.invalid/"));
    assert(!room_admin_origin("https://room.invalid@other.invalid"));
    assert(room_admin_post(o,"room.example.invalid",o,"1"));
    assert(!room_admin_post(o,"room.example.invalid","https://evil.invalid","1"));
    assert(!room_admin_post(o,"room.example.invalid",o,NULL));
    assert(!room_admin_post(o,"evil.invalid",o,"1"));
    room_settings v={0};
    assert(FORM("10\n-1200") && v.interval_ms==10000u && v.correction_mdeg==-1200);
    assert(FORM("3600\n10000") && v.interval_ms==3600000u);
    assert(!FORM("3601\n0"));
    assert(!FORM("0\n0"));
    assert(!FORM("10\n-10001"));
    assert(!FORM("10\n-0"));
    assert(!FORM("10\n0\n"));
    assert(!FORM("10\n0\0garbage"));
    puts("ROOM_ADMIN_PASS exact host/Origin, CSRF header, bounds and form");
}
