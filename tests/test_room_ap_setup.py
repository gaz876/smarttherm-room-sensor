import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from room_ap_setup import trial

def frame(c,state,t=0):
    return bytes((1,c,state))+t.to_bytes(8,"big")

class FakeSecurity:
    def __init__(self):
        self.steps=0
        self.cipher=None
        self.srp6a_ctx=self
    def authenticated(self): return self.cipher is not None
    def security_session(self, r):
        self.steps+=1
        if self.steps==1:
            assert r==""
            return "first"
        if self.steps==2:
            assert r=="device1"
            return "second"
        assert r=="device2"
        self.cipher=object()
    def encrypt_data(self,p):
        assert self.authenticated()
        return b"fixture/"+p
    def decrypt_data(self,p):
        assert p.startswith(b"checked/")
        return p[8:]

def mock(confirm,lose=False,bad=False):
    sent=[]
    def exchange(path,p):
        sent.append((path,p))
        if p in (b"first",b"second"):
            assert path=="/setup/handshake"
            return b"device1" if p==b"first" else b"device2"
        assert path=="/setup/packet" and p.startswith(b"fixture/\x01")
        cmd=p[9]
        if cmd==2: return b"checked/"+frame(1,1,123)
        if cmd==1: return b"checked/"+frame(1,2,122 if bad else 123)
        assert cmd==3 and int.from_bytes(p[10:],"big")==123
        if lose: raise TimeoutError()
        return b"checked/"+frame(4,3)
    try:
        r=trial(FakeSecurity(),exchange,b"synthetic",b"not-real",lambda:confirm,sleep=lambda _:None)
        assert r==("saved" if confirm else "not_saved")
    except TimeoutError:
        assert lose
    except ValueError:
        assert bad
    assert len([p for _,p in sent if p.startswith(b"fixture/\x01\x03")])==(1 if confirm and not bad else 0)

mock(True);mock(False);mock(True,lose=True);mock(True,bad=True)
print("ROOM_AP_CLIENT_PASS fixed two-step mutual proof API, bound DHCP trial, no implicit save or retry")
