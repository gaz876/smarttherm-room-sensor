#!/usr/bin/env python3
"""Owner-run SmartTherm Security 2 commissioning client for an isolated AP.

Not the stock Wi-Fi provisioner's application protocol. Only our two protected
endpoints are used. No discovery, plaintext Wi-Fi options or retry of SAVE.
No network call is made unless invoked by the operator's explicit command.
"""
import argparse
import getpass
import http.client
from pathlib import Path
import subprocess
import sys
import time

IDF_CLIENT = "30aaf64524299d3bde422ca9a2848090d1bc5d0f"  # public v5.5.2 tools
CAP = 1024
AP = "192.168.4.1"

def _bytes(value):
    return value.encode("latin-1") if isinstance(value, str) else value

def send(path, packet):
    if path not in ("/setup/handshake", "/setup/packet") or not 1 <= len(packet) <= CAP:
        raise ValueError("unapproved request")
    c = http.client.HTTPConnection(AP, 80, timeout=4)
    try:
        c.request("POST", path, packet, {"Content-Type": "application/octet-stream", "Connection": "close"})
        r = c.getresponse()
        if r.status != 200 or r.getheader("Content-Type") != "application/octet-stream":
            raise ValueError("protected protocol refused")
        raw = r.read(CAP + 1)
        if not 1 <= len(raw) <= CAP:
            raise ValueError("response size")
        return raw
    finally:
        c.close()

def establish(sec, exchange):
    request = sec.security_session("")
    for _ in range(2):
        if request is None:
            raise ValueError("early proof termination")
        response = exchange("/setup/handshake", _bytes(request))
        request = sec.security_session(response.decode("latin-1"))
    if request is not None or not sec.srp6a_ctx.authenticated() or sec.cipher is None:
        raise ValueError("mutual proof failed")

def response(sec, exchange, request):
    wire = sec.encrypt_data(request)
    raw = sec.decrypt_data(exchange("/setup/packet", wire))
    if type(raw) is not bytes or len(raw) != 11 or raw[0] != 1 or not 1 <= raw[1] <= 6 or raw[2] > 3:
        raise ValueError("bad authenticated reply")
    state, nonce = raw[2], int.from_bytes(raw[3:],"big")
    if (state in (1, 2)) != (nonce != 0):
        raise ValueError("inconsistent attempt")
    return raw[1], state, nonce

def trial(sec, exchange, ssid, password, approved, sleep=time.sleep, clock=time.monotonic):
    if not 1 <= len(ssid) <= 32 or not 8 <= len(password) <= 63:
        raise ValueError("invalid SSID or WPA2/3 password length")
    establish(sec, exchange)
    code,state,nonce=response(sec,exchange,b"\x01\x02"+bytes((len(ssid),len(password)))+ssid+password)
    if code != 1 or state not in (1,2) or not nonce:
        raise ValueError("test not accepted")
    end = clock() + 50
    while state != 2:
        if clock() >= end:
            raise TimeoutError("DHCP test timed out")
        sleep(0.35)
        code,state,active=response(sec,exchange,b"\x01\x01")
        if clock() >= end or code not in (1,3) or state not in (1,2) or active != nonce:
            raise ValueError("trial was not validated")
    if not approved():
        return "not_saved"  # owner may allow the AP to expire
    # Deliberately never retry after a timeout or unknown final receipt.
    code,_,_=response(sec,exchange,b"\x01\x03"+nonce.to_bytes(8,"big"))
    return "saved" if code==4 else "unknown"

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--idf-client", type=Path,required=True,help="trusted local ESP-IDF v5.5.2 checkout")
    parser.add_argument("--isolated-ap", action="store_true",required=True,
                        help="owner confirms isolated sensor AP at 192.168.4.1; never run on another network")
    a=parser.parse_args()
    base=a.idf_client.resolve(strict=True)
    head=subprocess.check_output(["git","-C",base,"rev-parse","HEAD"],text=True,timeout=4).strip()
    if head!=IDF_CLIENT:
        raise ValueError("wrong Espressif client revision")
    subprocess.run(["git","-C",base,"diff","--quiet","HEAD","--","tools/esp_prov","components/protocomm"],check=True,timeout=4)
    sys.path.insert(0,str(base/"tools/esp_prov"))
    from security.security2 import Security2
    username=getpass.getpass("Имя профиля настройки: ")
    proof=getpass.getpass("Индивидуальный секрет Security 2: ")
    ssid=getpass.getpass("SSID: ").encode()
    password=getpass.getpass("Пароль Wi-Fi: ").encode()
    if not 1<=len(username)<=32 or not 16<=len(proof)<=128:
        raise ValueError("invalid commissioning identity")
    sec=Security2(1,username,proof,False)
    result=trial(sec,send,ssid,password,lambda:input("DHCP проверен. Сохранить настройки? [да/нет] ").strip().lower()=="да")
    print({"saved":"Датчик подтвердил сохранение.","not_saved":"Сохранение не запрошено.",
           "unknown":"Нет подтверждения записи. Не повторяйте запрос; проверьте состояние устройства."}[result])

if __name__=="__main__":
    try:
        main()
    except Exception:
        print("Настройка остановлена. Если сохранение уже было запрошено, не повторяйте его: сначала проверьте результат.",file=sys.stderr)
        sys.exit(1)
