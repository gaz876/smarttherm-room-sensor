import os
from pathlib import Path
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from room_usb_commission import frame,wait_line
assert frame("mqtt_id",b"lab")==b"STC1\x0a\x00\x03\x00lab"
assert frame("setup_identity",b"x"*547)[4]==255
for args in (("nothing",b"test"),("cloud_token",b"x"*65),("mqtt_id",b"x\0y"),("setup_identity",b"A")):
    try:frame(*args)
    except ValueError:pass
    else:raise AssertionError(args[0])
for stream,success in ((b"I log\r\nSTC READY\r\n",True),(b"other STC READY\nSTC REFUSED\r\n",False)):
    r,w=os.pipe()
    try:
        os.write(w,stream)
        try:
            wait_line(r,b"STC READY",deadline=0.1)
            assert success
        except ValueError:
            assert not success
    finally:
        os.close(r);os.close(w)
print("ROOM_USB_COMMISSION_PASS explicit record layout, bounds and receipt framing; no USB connected")
