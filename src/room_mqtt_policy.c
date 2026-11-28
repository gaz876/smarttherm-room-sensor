#include "room_mqtt_policy.h"
#include <string.h>
static bool topic_ok(room_mqtt_span s){
    if(!s.bytes||!s.len||s.len>ROOM_MQTT_POLICY_TOPIC_MAX)return false;
    bool level=false;
    for(size_t i=0;i<s.len;++i){
        unsigned char c=(unsigned char)s.bytes[i];
        if(c=='/'){if(!level)return false;level=false;continue;}
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.'))return false;
        level=true;
    }
    return level;
}
bool room_mqtt_policy_allow(room_mqtt_role role,room_mqtt_op op,room_mqtt_span configured,
    room_mqtt_span requested,unsigned qos,bool retain,size_t payload,uint64_t now,uint64_t deadline){
    if(qos!=0||retain||!topic_ok(configured)||!topic_ok(requested)||
       configured.len!=requested.len||memcmp(configured.bytes,requested.bytes,configured.len)!=0)return false;
    switch(op){
        case ROOM_MQTT_SEND: if(role!=ROOM_MQTT_ROLE_SENSOR) return false; break;
        case ROOM_MQTT_DELIVER: if(role!=ROOM_MQTT_ROLE_RECEIVER) return false; break;
        case ROOM_MQTT_SUBSCRIBE: return role==ROOM_MQTT_ROLE_RECEIVER&&payload==0;
        default: return false;
    }
    return payload>0&&payload<=ROOM_MQTT_POLICY_PAYLOAD_MAX&&now<deadline;
}
