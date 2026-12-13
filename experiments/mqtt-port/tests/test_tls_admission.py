"""Defensive test of updated port only; no socket, upstream binary or credentials."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

root=Path(sys.argv[1])
port=root/"components/mosquitto/port"
tls=(port/"net__esp_tls.c").read_text()
broker=(port/"broker.c").read_text()
exact=re.search(r"^int net__set_tls_config\([^\n]+\n\{.*?^\}",tls,re.S|re.M)
assert exact
guard=broker.index("rc = net__set_tls_config(broker_config->tls_cfg);")
listener=broker.index("if (listeners__add_local",guard)
assert 0<listener-guard<6000
flow=broker[guard:listener]
assert "if (rc != MOSQ_ERR_SUCCESS)" in flow and "net__broker_cleanup();" in flow and "return rc;" in flow
host=r'''
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <assert.h>
#include <stdbool.h>
typedef struct {
    const unsigned char *servercert_buf,*serverkey_buf,*cacert_buf;
    unsigned servercert_bytes,serverkey_bytes,cacert_bytes;
    uint32_t tls_handshake_timeout_ms;
} esp_tls_cfg_server_t;
enum {MOSQ_ERR_SUCCESS=0,MOSQ_ERR_INVAL,MOSQ_ERR_NOMEM};
static esp_tls_cfg_server_t *tls_cfg;
static bool fail;
static void *mosquitto__calloc(size_t n,size_t size) {
    return fail?NULL:calloc(n,size);
}
'''
checks=r'''
int main(void) {
    const unsigned char b=1;
    esp_tls_cfg_server_t c={&b,&b,&b,1,1,1,2500};
    assert(net__set_tls_config(NULL)==MOSQ_ERR_INVAL);
    c.cacert_bytes=0;
    assert(net__set_tls_config(&c)==MOSQ_ERR_INVAL && tls_cfg==NULL);
    c.cacert_bytes=1;c.tls_handshake_timeout_ms=3001;
    assert(net__set_tls_config(&c)==MOSQ_ERR_INVAL && tls_cfg==NULL);
    c.tls_handshake_timeout_ms=2500;fail=true;
    assert(net__set_tls_config(&c)==MOSQ_ERR_NOMEM && tls_cfg==NULL);
    fail=false;
    assert(net__set_tls_config(&c)==MOSQ_ERR_SUCCESS && tls_cfg && tls_cfg->serverkey_buf==&b);
    assert(net__set_tls_config(&c)==MOSQ_ERR_INVAL);
    free(tls_cfg);
}
'''
with tempfile.TemporaryDirectory() as d:
    src=Path(d)/"test.c"; binary=Path(d)/"test"
    src.write_text(host+exact.group()+checks)
    subprocess.run([os.environ.get("CC","cc"),"-std=c11","-pedantic","-Wall","-Wextra","-Werror",
        "-fsanitize=undefined","-fno-sanitize-recover=all",src,"-o",binary],check=True)
    subprocess.run([binary],check=True,timeout=5)
print("ROOM_BROKER_TLS_GUARD_PASS identity, mutual trust, bounded timeout, OOM denies requested TLS")
