#include "room_service_config.h"
#include <string.h>
bool room_service_text(room_service_secret id,char *out,size_t cap) {
    if (!out || cap<2) return false;
    size_t n=0;
    out[cap-1]=0;
    if (!room_secure_service_read(id,out,cap-1,&n) || !n || n>=cap ||
        memchr(out,0,n)) {enroll_wipe(out,cap);return false;}
    out[n]=0;
    return true;
}
