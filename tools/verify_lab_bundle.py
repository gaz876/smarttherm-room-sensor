#!/usr/bin/env python3
"""Read-only integrity/layout check. Does not connect to serial or authorize OTA."""
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import struct
import sys

FILES={"bootloader.bin","partition-table.bin","room_sensor.bin","flasher_args.json",
       "IDF-SIZE.txt","IMAGE-INFO.txt","SOURCE_COMMIT"}
MAP={0:"bootloader.bin",0x8000:"partition-table.bin",0x120000:"room_sensor.bin"}
EXPECTED={
    "nvs":(1,2,0x9000,0x6000,0),
    "phy_init":(1,1,0xf000,0x1000,0),
    "room_wifi":(1,2,0x110000,0x6000,0),
    "factory":(0,0,0x120000,0x200000,0),
}

def validate(p, source=None):
    if set(x.name for x in p.iterdir())!=FILES|{"SHA256SUMS"}:
        raise ValueError("unexpected archive members")
    for x in p.iterdir():
        if x.is_symlink() or not x.is_file() or not 1<=x.stat().st_size<=0x200000:
            raise ValueError("nonregular or oversized member")
    listing={}
    for line in (p/"SHA256SUMS").read_text().splitlines():
        m=re.fullmatch(r"([0-9a-f]{64})  ([a-zA-Z0-9_.-]+)",line)
        if not m or m[2] not in FILES or m[2] in listing:
            raise ValueError("ambiguous checksum")
        listing[m[2]]=m[1]
    if set(listing)!=FILES:
        raise ValueError("missing checksum")
    for name,want in listing.items():
        if hashlib.sha256((p/name).read_bytes()).hexdigest()!=want:
            raise ValueError("digest mismatch: "+name)
    commit=(p/"SOURCE_COMMIT").read_text()
    if not re.fullmatch(r"[0-9a-f]{40}\n",commit) or (source and source+"\n"!=commit):
        raise ValueError("source mismatch")
    args=json.loads((p/"flasher_args.json").read_text())
    actual={int(k,16):PurePosixPath(v).name for k,v in args["flash_files"].items()}
    if len(args["flash_files"])!=len(MAP) or actual!=MAP:
        raise ValueError("write addresses differ")
    table=(p/"partition-table.bin").read_bytes()
    if len(table)%32 or len(table)>4096:
        raise ValueError("wrong table length")
    entries={}
    for i in range(0,len(table),32):
        row=table[i:i+32]
        marker=struct.unpack_from("<H",row)[0]
        if marker==0xffff:
            if any(x!=255 for x in table[i:]):
                raise ValueError("bad table padding")
            break
        if marker==0xebeb:
            if (row[2:16]!=b"\xff"*14 or row[16:]!=hashlib.md5(table[:i],usedforsecurity=False).digest()
                or any(x!=255 for x in table[i+32:])):
                raise ValueError("bad table digest/padding")
            break
        if marker!=0x50aa:
            raise ValueError("bad table signature")
        _,kind,sub,off,sz,raw,flags=struct.unpack("<HBBII16sI",row)
        label=raw.split(b"\0",1)[0].decode("ascii")
        if label in entries:
            raise ValueError("duplicate partition")
        entries[label]=(kind,sub,off,sz,flags)
    if entries!=EXPECTED:
        raise ValueError("partition map is not the fixed non-OTA lab layout")
    for name,limit in (("bootloader.bin",0x8000),("room_sensor.bin",0x200000)):
        image=(p/name).read_bytes()
        if not 24<len(image)<=limit or image[0]!=0xe9 or struct.unpack_from("<H",image,12)[0]!=5:
            raise ValueError("not a bounded ESP32-C3 image: "+name)
    return commit.strip(),(p/"room_sensor.bin").stat().st_size
if __name__=="__main__":
    try:
        if len(sys.argv) not in (2,3):
            raise ValueError("usage: verify_lab_bundle.py DIRECTORY [EXPECTED_COMMIT]")
        sha,size=validate(Path(sys.argv[1]),sys.argv[2] if len(sys.argv)==3 else None)
        print(f"ESP32-C3 measurement lab layout and SHA-256 verified: {sha} ({size} app bytes)")
    except (OSError,ValueError,TypeError,KeyError,struct.error) as error:
        print(f"Refused: {error}",file=sys.stderr)
        sys.exit(1)
