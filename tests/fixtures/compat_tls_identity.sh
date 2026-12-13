#!/bin/bash
# Called only inside the network-disabled disposable QEMU build container.
set -euo pipefail
umask 077
test "$#" -eq 1
scratch=$(mktemp -d)
output=$1
case "$output" in /*) ;; *) exit 2;; esac
test ! -e "$output"
trap 'rm -rf -- "$scratch"' EXIT
cd "$scratch"
openssl req -new -x509 -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes   -subj /CN=Room-QEMU-Ephemeral-CA -addext 'basicConstraints=critical,CA:TRUE'   -addext 'keyUsage=critical,keyCertSign,cRLSign' -days 2 -keyout ca.key -out ca.pem >/dev/null 2>&1
printf '%s\n' 'basicConstraints=critical,CA:FALSE' 'keyUsage=critical,digitalSignature'   'extendedKeyUsage=serverAuth' 'subjectAltName=DNS:room-qemu.invalid' > server.ext
printf '%s\n' 'basicConstraints=critical,CA:FALSE' 'keyUsage=critical,digitalSignature'   'extendedKeyUsage=clientAuth' > client.ext
for p in server client; do
  openssl req -new -newkey ec -pkeyopt ec_paramgen_curve:prime256v1 -nodes     -subj "/CN=Room-QEMU-$p" -keyout "$p.key" -out "$p.csr" >/dev/null 2>&1
  openssl x509 -req -in "$p.csr" -CA ca.pem -CAkey ca.key -CAcreateserial     -days 2 -extfile "$p.ext" -out "$p.pem" >/dev/null 2>&1
done
python3 - "$output" <<'PY'
from pathlib import Path
import sys
import time

where = Path(sys.argv[1])
files = {
    'ca_pem': 'ca.pem',
    'cert_pem': 'server.pem',
    'key_pem': 'server.key',
    'client_cert_pem': 'client.pem',
    'client_key_pem': 'client.key',
}
with where.open('x') as out:
    print('/* QEMU-only generated ephemeral fixtures, never publish this file. */',file=out)
    print(f'#define ROOM_COMPAT_EPOCH {int(time.time())+120}LL',file=out)
    for symbol,path in files.items():
        data = Path(path).read_bytes() + b'\0'
        print(f'static const unsigned char room_compat_qemu_tls_{symbol}[] = {{',file=out)
        for i in range(0,len(data),16):
            print('    '+','.join(str(v) for v in data[i:i+16])+',',file=out)
        print('};',file=out)
PY
