#include "room_broker_sessions.h"
#include <stdio.h>
#include <stdlib.h>
static unsigned count;
#define CHECK(x) do{++count;if(!(x)){fprintf(stderr,"FAIL %d\n",__LINE__);return EXIT_FAILURE;}}while(0)
int main(void){
    room_broker_sessions s={0};
    CHECK(!room_sessions_begin(NULL,1));
    CHECK(!room_sessions_begin(&s,0));
    CHECK(!room_sessions_bind(&s,1,1,1));
    CHECK(!room_sessions_close(&s,1,1,0));
    CHECK(room_sessions_begin(&s,1));
    CHECK(!room_sessions_begin(&s,2));
    CHECK(!room_sessions_bind(&s,1,0,1));
    CHECK(!room_sessions_bind(&s,1,3,1));
    CHECK(!room_sessions_bind(&s,2,1,1));
    CHECK(!room_sessions_bind(&s,1,1,0));
    CHECK(room_sessions_bind(&s,1,2,12));
    CHECK(room_sessions_bind(&s,1,1,11));
    CHECK(room_sessions_bind(&s,1,1,11));
    CHECK(!room_sessions_bind(&s,1,1,12));
    CHECK(!room_sessions_bind(&s,1,1,13));
    CHECK(!room_sessions_close(&s,1,1,12));
    CHECK(!room_sessions_close(&s,2,1,11));
    CHECK(room_sessions_live(&s,1,1)==11);
    CHECK(!room_sessions_live(&s,1,3));
    CHECK(!room_sessions_live(&s,2,1));
    CHECK(room_sessions_close(&s,1,1,11));
    CHECK(!room_sessions_close(&s,1,1,11));
    CHECK(!room_sessions_bind(&s,1,1,11));
    CHECK(!room_sessions_bind(&s,1,1,10));
    CHECK(!room_sessions_bind(&s,1,1,12));
    CHECK(room_sessions_bind(&s,1,1,13));
    CHECK(!room_sessions_close(&s,1,1,11));
    CHECK(room_sessions_live(&s,1,1)==13);
    CHECK(!room_sessions_end(&s,2));
    CHECK(room_sessions_end(&s,1));
    CHECK(!room_sessions_live(&s,1,1)&&!room_sessions_live(&s,1,2));
    CHECK(!room_sessions_end(&s,1));
    CHECK(!room_sessions_begin(&s,1));
    CHECK(room_sessions_begin(&s,2));
    CHECK(!room_sessions_bind(&s,1,1,14));
    CHECK(!room_sessions_bind(&s,2,1,13));
    CHECK(!room_sessions_bind(&s,2,2,12));
    CHECK(room_sessions_bind(&s,2,1,UINT64_MAX-1));
    CHECK(room_sessions_bind(&s,2,2,UINT64_MAX));
    CHECK(room_sessions_live(&s,2,2)==UINT64_MAX);
    CHECK(room_sessions_end(&s,2));
    CHECK(room_sessions_begin(&s,UINT64_MAX));
    CHECK(!room_sessions_bind(&s,UINT64_MAX,2,UINT64_MAX));
    CHECK(!room_sessions_bind(&s,UINT64_MAX,1,UINT64_MAX));
    CHECK(room_sessions_end(&s,UINT64_MAX));
    CHECK(!room_sessions_begin(&s,UINT64_MAX));
    CHECK(!room_sessions_begin(&s,1));
    printf("SESSION_BINDING_PASS checks=%u\n",count);return EXIT_SUCCESS;
}
