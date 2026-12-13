#!/usr/bin/env python3
"""Write a single explicit private record over the USB commissioning image.

No discovery or actual use by CI. Never put payloads into Git or logs. Complete
a production request only after the STC OK readback receipt.
"""
import argparse
import os
from pathlib import Path
import select
import stat
import sys
import termios
import time
import tty

FIELDS=(
    "web_cert","web_key","web_ca","web_origin","cloud_url","cloud_token","mqtt_host","mqtt_ca",
    "mqtt_user","mqtt_pass","mqtt_id","mqtt_role","controller_id","time_server","compat_mqtt",
)
NMAX=(2048,2048,2048,261,127,64,127,3071,63,95,32,19,31,15,191)
def frame(name,blob):
    if name not in FIELDS and name!="setup_identity": raise ValueError("name")
    i=255 if name=="setup_identity" else FIELDS.index(name)
    if i==255:
        if len(blob)!=547: raise ValueError("setup record size")
    elif not 1<=len(blob)<=NMAX[i]:
        raise ValueError("record size")
    if i not in (0,1,2,255) and b"\0" in blob: raise ValueError("text record")
    return b"STC1"+bytes((i,))+len(blob).to_bytes(2,"big")+b"\x00"+blob
def wait_line(fd, expected, size_limit=4096, deadline=25):
    """Match only complete exact replies; ignore firmware console noise."""
    end=time.monotonic()+deadline
    line=bytearray()
    for _ in range(size_limit):
        remain=end-time.monotonic()
        if remain<=0 or not select.select([fd],[],[],remain)[0]: break
        data=os.read(fd,1)
        if not data: continue
        if data==b"\n":
            value=line.rstrip(b"\r")
            if value==expected: return
            if value==b"STC REFUSED": raise ValueError("device refused")
            line.clear()
        elif len(line)<120:
            line+=data
        else:
            line[:]=b"!"*120
    raise TimeoutError("no verified receipt")
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--approved-local-usb",action="store_true",required=True)
    p.add_argument("--device",type=Path,required=True)
    p.add_argument("--record",choices=FIELDS+("setup_identity",),required=True)
    p.add_argument("--private-file",type=Path,required=True)
    a=p.parse_args()
    port=a.device.resolve(strict=True)
    if "/dev" not in list(map(str,port.parents)) or not stat.S_ISCHR(port.stat().st_mode):
        raise ValueError("not a local serial port")
    with a.private_file.open("rb") as f:
        record=frame(a.record,f.read(4097))
    fd=os.open(port,os.O_RDWR|os.O_NOCTTY|os.O_NONBLOCK)
    prior=termios.tcgetattr(fd)
    try:
        tty.setraw(fd)
        print("Перезапустите образ настройки, затем удерживайте BOOT. Жду готовность.",flush=True)
        wait_line(fd,b"STC READY")
        sent=0;end=time.monotonic()+8
        while sent<len(record):
            wait=end-time.monotonic()
            if wait<=0 or not select.select([],[fd],[],wait)[1]: raise TimeoutError()
            try: n=os.write(fd,record[sent:])
            except BlockingIOError: continue
            if n<=0: raise OSError()
            sent+=n
        wait_line(fd,b"STC OK",deadline=12)
        print("Запись подтверждена без раскрытия содержимого.")
    finally:
        termios.tcsetattr(fd,termios.TCSANOW,prior)
        os.close(fd)
if __name__=="__main__":
    try: main()
    except Exception:
        print("Запись не подтверждена. При неизвестном исходе не повторяйте её автоматически.",file=sys.stderr)
        sys.exit(1)
