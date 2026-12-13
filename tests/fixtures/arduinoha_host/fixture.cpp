#include "HADevice.h"
#include "HAMqtt.h"
#include "device-types/HAHVAC.h"
#include "device-types/HANumber.h"
#include "device-types/HABinarySensor.h"
#include "device-types/HASensor.h"
#include "device-types/HASwitch.h"
#include "device-types/HAText.h"
#include "Client.h"
#include "PubSubClient.h"
#include <cassert>
#include <string>
static unsigned received;
static void input(HANumeric n,HANumber*) { ++received; assert(std::fabs(n.toFloat()-22.5f)<0.001f); }
int main(int argc,char **argv) {
 char *id=argv[1],*name=argv[2];assert(argc==3);
 HADevice device;
 Client io(id);
 HAMqtt mqtt(io,device,8);
 HAHVAC hvac(nullptr,HAHVAC::TargetTemperatureFeature|HAHVAC::PowerFeature|HAHVAC::ModesFeature|HAHVAC::ActionFeature,HAHVAC::PrecisionP2);
 HANumber indoor(nullptr,HANumber::PrecisionP3);
 HABinarySensor ot(nullptr);
 HASensor boiler(nullptr);
 HASwitch relay(nullptr);
 HAText info(nullptr);
 device.setUniqueIdStr(id);
 device.setName(id,name);
 device.setSoftwareVersion("0.8.5.29  Dec 13 2026");
 device.setConfigurationUrl("http://192.168.200.201");
 device.enableSharedAvailability();
 device.enableLastWill();
 hvac.setNameUniqueIdStr(id,"Котёл","Boiler");hvac.setMinTemp(30);hvac.setMaxTemp(80);
 hvac.setTempStep(0.1);hvac.setModes(HAHVAC::OffMode|HAHVAC::HeatMode);
 hvac.setMode(HAHVAC::HeatMode);hvac.setAvailability(false);
 indoor.setNameUniqueIdStr(id,"T indoor","Tindoor");indoor.setMode(HANumber::ModeBox);
 indoor.setMin(-50);indoor.setMax(50);indoor.setStep(0.1);indoor.setState(22.5f,true);
 ot.setNameUniqueIdStr(id,"OpenTherm","OT");ot.setCurrentState(true);
 boiler.setNameUniqueIdStr(id,"Температура теплоносителя","BoilerT");boiler.setValue("40.001");
 relay.setNameUniqueIdStr(id,"Реле","Relay");
 info.setNameUniqueIdStr(id,"PID info","PIDinfo");
 assert(mqtt.begin("local.invalid",1883,"synthetic-user","synthetic-pass"));
 mqtt.loop();
 assert(io.state.connected && io.accepted==1 && io.denied>=3);
 assert(mqtt.publish((std::string("aha/")+id+"/"+id+"_BoilerT/stat_t").c_str(),"40.001",true));
 assert(io.readings==1);
 mqtt.loop();
 const std::string discovery=std::string("homeassistant/climate/")+id+"/"+id+"_Boiler/config";
 const std::string body=std::string("{\"name\":\"")+std::string(4096,'x')+"\"}";
 assert(mqtt.beginPublish(discovery.c_str(),body.size(),true));
 assert(mqtt._mqtt->write(reinterpret_cast<const uint8_t*>(body.data()),body.size())==body.size());
 assert(mqtt.endPublish() && io.discarded==1 && io.state.connected);
 assert(mqtt.publish((std::string("aha/")+id+"/"+id+"_BoilerT/stat_t").c_str(),"40.001",true));
 assert(io.readings==2);
 indoor.onCommand(input);
 const auto t=std::string("aha/")+id+"/"+id+"_Tindoor/cmd_t";
 mqtt.processMessage(t.c_str(),reinterpret_cast<const uint8_t*>("22.500"),6);
 assert(!received);
 io.temperature("22500");
 for (int i=0;i<32 && io.available();++i) mqtt.loop();
 assert(received==1);
}
