#include "smart_mqtt.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const smart_mqtt_cfg cfg={"Lab_1","user1","pass1"};
static uint8_t input[SMART_MQTT_PACKET_CAP],reply[SMART_MQTT_REPLY_CAP];
static smart_mqtt state;
static size_t replies,calls;
static uint8_t body[SMART_MQTT_PACKET_CAP];
static char received[96];
static bool retained;
static size_t put(size_t p,const char *s) {
    const size_t n=strlen(s);
    assert(p+2+n<=sizeof body);
    body[p++]=(uint8_t)(n>>8);body[p++]=(uint8_t)n;
    memcpy(body+p,s,n);return p+n;
}
static size_t frame(uint8_t kind,size_t n) {
    size_t off=0,rc=n;
    input[off++]=kind;
    do { uint8_t b=(uint8_t)(rc&127);rc>>=7;input[off++]=(uint8_t)(b|(rc?128:0)); } while (rc);
    assert(off+n<=sizeof input);
    memcpy(input+off,body,n);
    return off+n;
}
static size_t connection(const char *id,const char *will,const char *payload,
                         const char *user,const char *pass) {
    memcpy(body,"\x00\x04""MQTT""\x04\xe6\x00\x3c",10);
    size_t n=put(10,id);n=put(n,will);n=put(n,payload);n=put(n,user);n=put(n,pass);
    return frame(0x10,n);
}
static void seen(void *c,const char *topic,size_t n,const char *payload,size_t len,bool r) {
    assert(c==NULL);
    assert(len==2 && !memcmp(payload,"ON",2));
    assert(n<sizeof received);
    memcpy(received,topic,n);received[n]=0;
    retained=r;
    calls++;
}
static smart_mqtt_result rx(size_t n) {
    return smart_mqtt_rx(&state,&cfg,input,n,reply,&replies,seen,NULL);
}
static void connect_ok(void) {
    const size_t n=connection("Lab_1","aha/Lab_1/avty_t","offline","user1","pass1");
    assert(rx(n)==SMART_MQTT_OK && replies==4 && !memcmp(reply,"\x20\x02\0\0",4));
    assert(state.connected && !state.subscribed && state.keepalive_seconds==60);
}
static void p(uint8_t flags,const char *topic,const char *payload,size_t old) {
    size_t n=put(0,topic),len=strlen(payload);
    memcpy(body+n,payload,len);n+=len;
    assert(rx(frame((uint8_t)(0x30|flags),n))==SMART_MQTT_OK && replies==0);
    assert(calls==old);
}
int main(void) {
    size_t n,total;
    assert(smart_mqtt_config_valid(&cfg));
    assert(!smart_mqtt_config_valid(&(smart_mqtt_cfg){"Lab/#","user","pass"}));
    assert(!smart_mqtt_config_valid(&(smart_mqtt_cfg){"Lab","user",""}));
    assert(!smart_mqtt_config_valid(&(smart_mqtt_cfg){"Lab","\xc0\x80","abc"}));
    assert(smart_mqtt_frame_size(NULL,0,&total)==SMART_MQTT_FRAME_INCOMPLETE);
    assert(smart_mqtt_frame_size((const uint8_t *)"\x82\xfe\x0f",3,&total)==SMART_MQTT_FRAME_INVALID);
    assert(smart_mqtt_frame_size((const uint8_t *)"\x82\x80\x00",3,&total)==SMART_MQTT_FRAME_INVALID);
    assert(smart_mqtt_frame_size((const uint8_t *)"\x82\x80\x81",3,&total)==SMART_MQTT_FRAME_INVALID);
    n=connection("Lab_1","aha/Lab_1/avty_t","offline","user1","pass1");
    for (size_t i=0;i<n;++i)
        assert(smart_mqtt_frame_size(input,i,&total)==SMART_MQTT_FRAME_INCOMPLETE);
    assert(smart_mqtt_frame_size(input,n,&total)==SMART_MQTT_FRAME_COMPLETE&&total==n);
    assert(smart_mqtt_frame_size(input,n+1,&total)==SMART_MQTT_FRAME_COMPLETE&&total==n);
    assert(rx(n+1)==SMART_MQTT_CLOSE);
    assert(rx(connection("Lab_2","aha/Lab_1/avty_t","offline","user1","pass1"))==SMART_MQTT_REFUSE);
    assert(reply[3]==2&&!state.connected);
    assert(rx(connection("Lab_1","aha/Lab_1/avty_t","offline","user1","pass2"))==SMART_MQTT_REFUSE);
    assert(reply[3]==4&&!state.connected);
    assert(rx(connection("Lab_1","aha/Lab_2/avty_t","offline","user1","pass1"))==SMART_MQTT_REFUSE);
    assert(reply[3]==5&&!state.connected);
    assert(rx(connection("Lab_1","aha/Lab_1/avty_t","online","user1","pass1"))==SMART_MQTT_REFUSE);
    assert(reply[3]==5&&!state.connected);
    n=connection("Lab_1","aha/Lab_1/avty_t","offline","user1","pass1");
    input[9]=0xe4;
    assert(rx(n)==SMART_MQTT_CLOSE);
    input[0]=0xc0;input[1]=0;
    assert(rx(2)==SMART_MQTT_CLOSE);
    connect_ok();
    assert(!smart_mqtt_temperature(&state,&cfg,"23500",5,input,sizeof input));
    body[0]=0x21;body[1]=0x43;
    size_t pos=put(2,"#");body[pos++]=0;
    pos=put(pos,"aha/+/avty_t");body[pos++]=0;
    pos=put(pos,"aha/Lab_1/Lab_1_Tindoor/cmd_t");body[pos++]=2;
    assert(rx(frame(0x82,pos))==SMART_MQTT_OK);
    assert(replies==7&&!memcmp(reply,"\x90\x05\x21\x43\x80\x80\x00",7));
    assert(state.subscribed);
    n=smart_mqtt_temperature(&state,&cfg,"-1250",5,input,sizeof input);
    assert(n==4+strlen("aha/Lab_1/Lab_1_Tindoor/cmd_t")+5&&input[0]==0x30);
    assert(input[n-5]=='-'&&!memcmp(input+n-5,"-1250",5));
    assert(!smart_mqtt_temperature(&state,&cfg,"22.500",6,input,sizeof input));
    assert(!smart_mqtt_temperature(&state,&cfg,"50001",5,input,sizeof input));
    assert(!smart_mqtt_temperature(&state,&cfg,"-0",2,input,sizeof input));
    assert(!smart_mqtt_temperature(&state,&cfg,"1e2",3,input,sizeof input));
    assert(!smart_mqtt_temperature(&state,&cfg,"23500",5,input,n-10));
    assert(!smart_mqtt_temperature(&state,&cfg,"2.",2,input,sizeof input));
    p(1,"aha/Lab_1/Lab_1_Flame/stat_t","ON",1);
    assert(retained&&!strcmp(received,"aha/Lab_1/Lab_1_Flame/stat_t"));
    p(0,"aha/Lab_1/Lab_1_OT/stat_t","ON",2);
    assert(!retained&&!strcmp(received,"aha/Lab_1/Lab_1_OT/stat_t"));
    p(0,"aha/Lab_1/Lab_1_Tindoor/cmd_t","ON",2);
    p(1,"homeassistant/sensor/Lab_1/config","a-discovery-record",2);
    p(0,"aha/Lab_2/Lab_2_OT/stat_t","ON",2);
    p(0,"aha/Lab_1/Lab_1_OT/stat_t","123456789012345678901234567890123",2);
    input[0]=0xc0;input[1]=0;
    assert(rx(2)==SMART_MQTT_OK&&replies==2&&reply[0]==0xd0&&reply[1]==0);
    input[0]=0xe0;input[1]=0;
    assert(rx(2)==SMART_MQTT_DISCONNECT&&!state.connected&&!replies);
    connect_ok();
    body[0]=0x21;body[1]=0x43;
    pos=2;
    for (size_t i=0;i<510;++i) {
        pos=put(pos,"#");body[pos++]=1;
    }
    assert(rx(frame(0x82,pos))==SMART_MQTT_OK&&replies==515);
    assert(!memcmp(reply,"\x90\x80\x04\x21\x43\x80",6)&&reply[514]==0x80);
    assert(!state.subscribed);
    body[0]=0;body[1]=1;pos=put(2,"a#");body[pos++]=0;
    assert(rx(frame(0x82,pos))==SMART_MQTT_CLOSE&&!replies);
    connect_ok();
    pos=put(0,"bad/#");memcpy(body+pos,"ON",2);
    assert(rx(frame(0x30,pos+2))==SMART_MQTT_CLOSE&&!replies&&calls==2);
    connect_ok();
    pos=put(0,"aha/Lab_1/Lab_1_Flame/stat_t");memcpy(body+pos,"ON",2);
    assert(rx(frame(0x32,pos+2))==SMART_MQTT_CLOSE&&calls==2);
    puts("PASS: framing, auth, retain/Will, filter QoS/suback, narrow dispatch, disconnect");
    return 0;
}
