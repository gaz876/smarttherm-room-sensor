#include "room_mqtt_policy.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define S(s) ((room_mqtt_span){s,sizeof(s)-1})
int main(void){
    room_mqtt_span t=S("test/room/value");
    for(int r=0;r<4;++r)for(int o=0;o<4;++o){
        bool expected=(r==ROOM_MQTT_ROLE_SENSOR&&o==ROOM_MQTT_SEND)||(r==ROOM_MQTT_ROLE_RECEIVER&&o==ROOM_MQTT_DELIVER)||(r==ROOM_MQTT_ROLE_RECEIVER&&o==ROOM_MQTT_SUBSCRIBE);
        assert(room_mqtt_policy_allow((room_mqtt_role)r,(room_mqtt_op)o,t,t,0,false,o==ROOM_MQTT_SUBSCRIBE?0:1,10,11)==expected);
    }
    room_mqtt_span bad[]={S("test/room/+"),S("test/#"),S("test//value"),S("/test/room/value"),S("test/room/value/"),S("test/room/Value"),S("test/room/value\0x"),S("test/room/valu"),{NULL,1},{"",0}};
    for(size_t i=0;i<sizeof bad/sizeof *bad;++i){
        assert(!room_mqtt_policy_allow(ROOM_MQTT_ROLE_SENSOR,ROOM_MQTT_SEND,t,bad[i],0,false,1,10,11));
        if(i!=5&&i!=7)assert(!room_mqtt_policy_allow(ROOM_MQTT_ROLE_SENSOR,ROOM_MQTT_SEND,bad[i],bad[i],0,false,1,10,11));
    }
    char long_topic[128];memset(long_topic,'x',sizeof long_topic);
    assert(!room_mqtt_policy_allow(ROOM_MQTT_ROLE_SENSOR,ROOM_MQTT_SEND,(room_mqtt_span){long_topic,128},(room_mqtt_span){long_topic,128},0,false,1,10,11));
    for(unsigned qos=0;qos<3;++qos)for(int retain=0;retain<2;++retain)for(size_t n=0;n<18;++n)for(uint64_t now=9;now<12;++now){
        bool expected=qos==0&&!retain&&n>0&&n<=16&&now<10;
        assert(room_mqtt_policy_allow(ROOM_MQTT_ROLE_SENSOR,ROOM_MQTT_SEND,t,t,qos,retain!=0,n,now,10)==expected);
        assert(room_mqtt_policy_allow(ROOM_MQTT_ROLE_RECEIVER,ROOM_MQTT_DELIVER,t,t,qos,retain!=0,n,now,10)==expected);
    }
    assert(!room_mqtt_policy_allow(ROOM_MQTT_ROLE_RECEIVER,ROOM_MQTT_SUBSCRIBE,t,t,0,false,1,0,0));
    puts("MQTT_POLICY_OFFLINE_PASS");
}
