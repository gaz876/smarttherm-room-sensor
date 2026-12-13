import hashlib
import json
import pathlib
import struct
import sys
import tempfile
sys.path.insert(0,str(pathlib.Path(__file__).resolve().parents[1]/"tools"))
from verify_lab_bundle import EXPECTED, FILES, MAP, validate

with tempfile.TemporaryDirectory() as d:
    p=pathlib.Path(d)
    source="a"*40
    table=b"".join(struct.pack("<HBBII16sI",0x50aa,k,s,o,n,name.encode(),f)
                   for name,(k,s,o,n,f) in EXPECTED.items())
    md=bytes.fromhex("ebeb")+"".join(["\xff"]*14).encode("latin1")+hashlib.md5(table,usedforsecurity=False).digest()
    image=bytearray(200);image[0]=0xe9;image[12]=5
    def write(name,data):
        (p/name).write_bytes(data)
    for name in FILES:
        write(name,b"example\n")
    for name in ("room_sensor.bin","bootloader.bin"):
        write(name,image)
    write("partition-table.bin",table+md+b"\xff"*32)
    write("SOURCE_COMMIT",(source+"\n").encode())
    write("flasher_args.json",json.dumps({"flash_files":{hex(k):name for k,name in MAP.items()}}).encode())
    def checks():
        (p/"SHA256SUMS").write_text("".join(f"{hashlib.sha256((p/n).read_bytes()).hexdigest()}  {n}\n" for n in sorted(FILES)))
    def refuse(src=source):
        try:validate(p,src)
        except ValueError:return
        raise AssertionError("invalid artifact accepted")
    checks()
    assert validate(p,source)==(source,len(image))
    refuse("b"*40)
    write("room_sensor.bin",b"modified")
    refuse(); checks(); refuse()
    write("room_sensor.bin",image);checks()
    write("partition-table.bin",table+md[:-1]+b"\x00")
    checks();refuse()
print("LAB_ARTIFACT_CHECK_PASS reference, wrong SHA, tamper, wrong chip format and partition checksum")
