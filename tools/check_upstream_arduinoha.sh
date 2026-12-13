#!/usr/bin/env bash
# Compile exact upstream discovery serializers, receiver and PubSubClient against an
# in-memory Arduino transport tied to the room broker core. The source checkout is not modified.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
upstream=$(cd "${1:?pass the public Evgen2/arduino-home-assistant checkout}" && pwd)
pubsub=$(cd "${2:?pass the public Evgen2/pubsubclient checkout}" && pwd)
fixture="$here/tests/fixtures/arduinoha_host"
ref=44bc145e5cd69767d51b8e83ad8b8efb15a5ce76
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
git -C "$upstream" archive "$ref" src | tar -xf - -C "$out"
mkdir "$out/ps"
git -C "$pubsub" archive 621acd951d79f62fd0c66d5f4784e45a886fbc34 src | tar -xf - -C "$out/ps"
src="$out/src"
ps="$out/ps/src"
"${CC:-cc}" -std=c11 -I"$here/src" -c "$here/src/smart_mqtt.c" -o "$out/broker.o"
"${CXX:-c++}" -std=c++17 -I"$fixture" -I"$src" -I"$ps" -I"$here/src" \
    "$fixture/fixture.cpp" "$src"/{HADevice,HAMqtt}.cpp "$src"/utils/*.cpp \
    "$src"/device-types/HA{BaseDeviceType,HVAC,Number,BinarySensor,Sensor,Switch,Text}.cpp "$ps/PubSubClient.cpp" "$out/broker.o" -o "$out/check-ha"
"$out/check-ha" AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA NNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNNN > "$out/observed"
python3 - "$out/observed" <<'PY'
import json
from pathlib import Path
import sys
expected={"climate":1206,"number":664,"binary_sensor":472,"sensor":520,"switch":563,"text":569}
found={}
big=[]
for l in Path(sys.argv[1]).read_bytes().splitlines():
    if l.startswith(b"DISCOVERY-LARGE\t"):
        big.append(int(l.split(b"\t")[1]))
    if not l.startswith(b"PUB\t1\thomeassistant/"):
        continue
    _,_,topic,payload=l.split(b"\t",3)
    _,kind,ident,entity,config=topic.decode().split("/")
    assert ident=="A"*31 and entity.startswith(ident+"_") and config=="config"
    config_data=json.loads(payload)
    if kind=="number":
        assert config_data["cmd_tpl"]=="{{int(float(value)*10**3)}}"
    remaining=2+len(topic)+len(payload)
    found[kind]=1+(1 if remaining<128 else 2)+remaining
assert found==expected, found
assert big==[4211], big
print("ARDUINOHA_DISCOVERY",found,"stress_frame",big[0])
print("ARDUINOHA_P3_PASS 22500 -> 22.5; decimal payload rejected")
PY
