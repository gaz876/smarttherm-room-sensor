#pragma once
#include "IPAddress.h"
#include <cassert>
#include <deque>
#include <string>
#include <vector>
#include <iostream>
extern "C" {
#include "smart_mqtt.h"
}
class Client {
    const smart_mqtt_cfg cfg;
    std::vector<uint8_t> tx;
    std::deque<uint8_t> rx;
    bool live=false;
    static void report(void *ctx,const char *t,size_t tn,const char *p,size_t pn,bool retained) {
        auto &self=*static_cast<Client*>(ctx);
        if (std::string(p,pn)=="40.001") {
            assert(retained && std::string(t,tn).find("_BoilerT/stat_t")!=std::string::npos);
            ++self.readings;
        }
    }
public:
    smart_mqtt state{};
    unsigned accepted=0, denied=0, readings=0, discarded=0;
    Client(const char* id):cfg{id,"synthetic-user","synthetic-pass"}{}
    uint8_t connected() const { return live; }
    int connect(const char*,uint16_t) {live=true;return 1;}
    int connect(IPAddress,uint16_t) {live=true;return 1;}
    void stop(){ live=false; }
    void flush(){}
    int available() const {return static_cast<int>(rx.size());}
    int read(){if(rx.empty())return -1;int v=rx.front();rx.pop_front();return v;}
    size_t write(uint8_t b){return write(&b,1);}
    size_t write(const uint8_t *b,size_t n) {
        tx.insert(tx.end(),b,b+n);
        size_t count=0;
        auto shape=smart_mqtt_frame_size(tx.data(),tx.size(),&count);
        if(shape==SMART_MQTT_FRAME_INVALID) {
            assert(smart_mqtt_discard_prefix(&state,&cfg,tx.data(),tx.size(),&count)!=SMART_MQTT_FRAME_INVALID);
            if(!count || tx.size()<count) return n;
            assert(count==tx.size());
            std::cout<<"DISCOVERY-LARGE\t"<<count<<"\n";
            ++discarded;
        } else if(shape==SMART_MQTT_FRAME_COMPLETE) {
            assert(count==tx.size());
            if(tx[0]==0x31) {
                size_t start=(tx[1]&128)?3:2;
                size_t tn=256u*tx[start]+tx[start+1];
                std::string topic(reinterpret_cast<const char*>(tx.data()+start+2),tn);
                if(topic.rfind("homeassistant/",0)==0) {
                    const char *body=reinterpret_cast<const char*>(tx.data()+start+2+tn);
                    std::cout<<"PUB\t1\t"<<topic<<"\t"<<std::string(body,tx.size()-start-2-tn)<<"\n";
                }
            }
            uint8_t response[SMART_MQTT_REPLY_CAP];
            size_t len=0;
            assert(smart_mqtt_rx(&state,&cfg,tx.data(),count,response,&len,report,this)==SMART_MQTT_OK);
            if(len==5 && response[0]==0x90) {
                if(response[4]==0x80)++denied;
                else {assert(response[4]==0);++accepted;}
            }
            rx.insert(rx.end(),response,response+len);
        } else return n;
        tx.clear();
        return n;
    }
    void temperature(const char *p) {
        uint8_t frame[128];
        size_t n=smart_mqtt_temperature(&state,&cfg,p,strlen(p),frame,sizeof frame);
        assert(n>0);
        rx.insert(rx.end(),frame,frame+n);
    }
};
