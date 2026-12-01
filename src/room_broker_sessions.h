#ifndef ROOM_BROKER_SESSIONS_H
#define ROOM_BROKER_SESSIONS_H
#include <stdbool.h>
#include <stdint.h>
/* Serialized trusted broker owner only. A session is an authenticated native
 * connection ID, never a peer field. Caller must check lifecycle admission and
 * invalidate staged work on close/end before allowing another binding. */
typedef struct {
    uint64_t generation, current[2], high[2];
    bool active;
} room_broker_sessions;
static inline bool room_sessions_begin(room_broker_sessions *s,uint64_t gen){
    if(!s||s->active||!gen||gen<=s->generation||s->current[0]||s->current[1])return false;
    s->generation=gen;s->active=true;return true;
}
static inline uint64_t room_sessions_live(const room_broker_sessions *s,uint64_t gen,unsigned role){
    return s&&s->active&&gen&&gen==s->generation&&role>=1&&role<=2?s->current[role-1]:0;
}
static inline bool room_sessions_bind(room_broker_sessions *s,uint64_t gen,unsigned role,uint64_t id){
    if(!s||!s->active||!gen||gen!=s->generation||role<1||role>2||!id)return false;
    unsigned i=role-1,j=1-i;
    if(id==s->current[i])return true;
    if(s->current[i]||id<=s->high[i]||id==s->high[j]||id==s->current[j])return false;
    s->current[i]=id;s->high[i]=id;return true;
}
static inline bool room_sessions_close(room_broker_sessions *s,uint64_t gen,unsigned role,uint64_t id){
    if(!id||room_sessions_live(s,gen,role)!=id)return false;
    s->current[role-1]=0;return true;
}
static inline bool room_sessions_end(room_broker_sessions *s,uint64_t gen){
    if(!s||!s->active||!gen||gen!=s->generation)return false;
    s->current[0]=0;s->current[1]=0;s->active=false;return true;
}
#endif
