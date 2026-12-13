#!/usr/bin/env python3
"""Exercise the actual candidate accept/read/write functions with synthetic fds.

Usage: python3 tests/test_mosq_tls_ownership.py /path/to/esp-protocols/components/mosquitto/port/net__esp_tls.c
Requires the TLS session ownership candidate already applied. Does not open sockets.
"""
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile

PREFIX = "\n#include <stdbool.h>\n#include <stddef.h>\n#include <stdint.h>\n#include <assert.h>\n#include <errno.h>\n#include <stdio.h>\n#include <sys/types.h>\n#define MAX_CONNECTIONS 4\n#define INVALID_SOCKET (-1)\n#define IPPROTO_TCP 6\n#define TCP_NODELAY 1\n#define MSG_NOSIGNAL 0x1000\n#define ESP_TLS_ERR_SSL_WANT_READ (-42)\n#define ESP_TLS_ERR_SSL_WANT_WRITE (-43)\n#define MOSQ_LOG_ERR 1\n#define MOSQ_LOG_NOTICE 1\n#define MOSQ_LOG_WARNING 1\n#define G_SOCKET_CONNECTIONS_INC() ((void)0)\ntypedef int mosq_sock_t;\ntypedef struct {int live;} esp_tls_t;\ntypedef struct {unsigned tls_handshake_timeout_ms;} esp_tls_cfg_server_t;\ntypedef struct {int client_count,max_connections;unsigned port;} listener_t;\nstruct mosquitto__listener_sock {int sock;listener_t *listener;};\nstruct mosquitto {int sock; listener_t *listener; const char *address;unsigned remote_port;};\nstatic struct {struct C {bool set_tcp_nodelay,connection_messages;} *config;} db;\nstruct esp_tls_context {int sock;esp_tls_t *tls;};\nstatic struct esp_tls_context tls_ctx[MAX_CONNECTIONS];\nstatic esp_tls_cfg_server_t cfg={.tls_handshake_timeout_ms=1000};\nstatic esp_tls_cfg_server_t *tls_cfg=&cfg;\nstatic int closes, deletes, init_calls, handshake_calls, read_result, write_result;\nstatic bool nonblock_ok, init_ok, handshake_ok, context_ok, fd_open, nonblocking;\nstatic struct mosquitto ctx;\nstatic esp_tls_t tls;\nstatic int mock_close(int sock){assert(sock==12&&fd_open);closes++;fd_open=false;return 0;}\n#define COMPAT_CLOSE mock_close\nstatic int accept(int sock,void *addr,int len){ assert(sock==5&&!addr&&!len&&!fd_open);fd_open=true;return 12; }\nstatic int setsockopt(int sock,int p,int t,const void *o,size_t len) {(void)sock;(void)p;(void)t;(void)o;(void)len;return 0;}\nstatic void log__printf(void *ignored, int level,const char *fmt,...) {(void)ignored;(void)level;(void)fmt;}\nstatic int net__socket_nonblock(int *sock){assert(*sock==12&&fd_open);if(!nonblock_ok){mock_close(*sock);*sock=-1;return 1;}nonblocking=true;return 0;}\nstatic esp_tls_t *esp_tls_init(void){assert(nonblocking&&fd_open);init_calls++;if(!init_ok)return NULL;tls.live=1;return &tls;}\nstatic void esp_tls_server_session_delete(esp_tls_t *s){assert(s==&tls&&tls.live);tls.live=0;deletes++;}\nstatic int esp_tls_server_session_create(esp_tls_cfg_server_t *a,int sock,esp_tls_t *s){assert(a==&cfg&&sock==12&&nonblocking&&s==&tls&&tls.live);handshake_calls++;return handshake_ok?0:1;}\nstatic struct mosquitto *context__init(int sock){assert(sock==12&&tls.live);ctx.sock=sock;return context_ok?&ctx:NULL;}\nstatic void context__cleanup(struct mosquitto *m,bool unused){(void)m;(void)unused;assert(!\"unexpected\");}\nstatic ssize_t esp_tls_conn_read(esp_tls_t *s,void *buf,size_t count){assert(s==&tls&&s->live&&buf&&count);return read_result;}\nstatic ssize_t esp_tls_conn_write(esp_tls_t *s,const void *buf,size_t count){assert(s==&tls&&s->live&&buf&&count);return write_result;}\nstatic ssize_t read(int fd,void *buf,size_t count){(void)fd;(void)buf;(void)count;assert(!\"unexpected plaintext read\");return -1;}\nstatic ssize_t send(int fd,const void *buf,size_t count,int flags){(void)fd;(void)buf;(void)count;(void)flags;assert(!\"unexpected plaintext write\");return -1;}\n"
SUFFIX = "\nstatic void reset(void){\n    static struct C config;\n    db.config=&config;\n    closes=deletes=init_calls=handshake_calls=0;\n    for(int i=0;i<MAX_CONNECTIONS;i++)tls_ctx[i]=(struct esp_tls_context){.sock=-1};\n    nonblock_ok=init_ok=handshake_ok=context_ok=true;\n    fd_open=nonblocking=false;tls.live=0;\n}\nint main(void){\n    listener_t listener={.max_connections=4};\n    struct mosquitto__listener_sock ls={.sock=5,.listener=&listener};\n    reset();\n    nonblock_ok=false;assert(!net__socket_accept(&ls)&&closes==1&&!init_calls);\n    reset();\n    listener.client_count=4;assert(!net__socket_accept(&ls)&&closes==1&&!init_calls);\n    listener.client_count=0;reset();\n    for(int i=0;i<MAX_CONNECTIONS;i++)tls_ctx[i].sock=30+i;\n    assert(!net__socket_accept(&ls)&&closes==1&&!init_calls);\n    reset();init_ok=false;\n    assert(!net__socket_accept(&ls)&&closes==1&&!deletes&&!handshake_calls&&tls_ctx[0].sock==-1);\n    reset();handshake_ok=false;\n    assert(!net__socket_accept(&ls)&&closes==1&&deletes==1&&handshake_calls==1&&tls_ctx[0].sock==-1);\n    reset();context_ok=false;\n    assert(!net__socket_accept(&ls)&&closes==1&&deletes==1&&handshake_calls==1&&tls_ctx[0].sock==-1);\n    reset();cfg.tls_handshake_timeout_ms=1001;\n    assert(!net__socket_accept(&ls)&&closes==1&&deletes==1&&!handshake_calls);\n    reset();cfg.tls_handshake_timeout_ms=1000;\n    assert(net__socket_accept(&ls)==&ctx&&fd_open&&tls.live&&tls_ctx[0].sock==12&&closes==0);\n    char b[4];read_result=ESP_TLS_ERR_SSL_WANT_READ;write_result=ESP_TLS_ERR_SSL_WANT_WRITE;\n    assert(net__read(&ctx,b,sizeof b)==-1&&errno==EAGAIN);\n    assert(net__write(&ctx,b,sizeof b)==-1&&errno==EAGAIN);\n    read_result=ESP_TLS_ERR_SSL_WANT_WRITE;write_result=ESP_TLS_ERR_SSL_WANT_READ;\n    assert(net__read(&ctx,b,sizeof b)==-1&&errno==EIO);\n    assert(net__write(&ctx,b,sizeof b)==-1&&errno==EIO);\n    release_tls(ctx.sock);mock_close(ctx.sock);\n    assert(net__read(&ctx,b,sizeof b)==-1&&errno==EIO);\n    assert(net__write(&ctx,b,sizeof b)==-1&&errno==EIO);\n    assert(closes==1&&deletes==1&&tls_ctx[0].sock==-1&&!tls_ctx[0].tls);\n    puts(\"BROKER TLS HOST PASS: preauth cap, nonblock order, init/handshake/context failures, timeout limits, WANT errno, fd reuse, no plaintext fallback\");\n}\n"

def section(source, start, end):
    lo = source.index(start)
    return source[lo:source.index(end, lo)]

def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    source = Path(sys.argv[1]).read_text(encoding="utf-8")
    accept = section(source, "/* The pinned IDF TLS-session destructor", "int net__load_certificates")
    io = section(source, "ssize_t net__read(", "int net__socket_nonblock(mosq_sock_t *sock)")
    with tempfile.TemporaryDirectory(prefix="smarttherm-mosq-tls-") as directory:
        c = Path(directory) / "mock.c"
        bin_file = Path(directory) / "mock"
        c.write_text(PREFIX + accept + io + SUFFIX, encoding="utf-8")
        cc = shlex.split(os.environ.get("CC", "cc"))
        subprocess.run(cc + ["-std=c11", "-Wall", "-Wextra", "-Werror", "-pedantic",
                             str(c), "-o", str(bin_file)], check=True)
        subprocess.run([str(bin_file)], check=True)

if __name__ == "__main__":
    main()
