# Next authorization and gates

1. Do not connect this software to heating. For a common/secure SmartTherm
   path decide whether the installed controller really supports TLS, or
   explicitly approve a separate isolated MQTT bridge/segment. The pinned
   public controller uses plain WiFiClient; enabling a cleartext broker on
   the ordinary LAN, or flashing the controller, is not authorized.
2. Before network admission finish a maintained native LAN broker listener
   with the reconciled TLS/session/ACL patches and actual stalled-handshake,
   budget, teardown and resource tests. External TLS MQTT only publishes
   generic sensor readings; heating commands are intentionally disabled.
3. Before any authorized physical commissioning, confirm board/profile,
   USB/BOOT, protected HMAC key provenance, local clock source, individually
   approved mTLS administrator CA, MQTT ACL and OTA signer. Initial USB
   commissioning has no networking and no automated write to eFuses.
4. After authorization test the initial protected AP and STA reconnect,
   no AP on loss, real I²C/secure NVS, authenticated local UI, broker
   transport, simultaneous MQTT/HTTPS/OTA task/heap footprint, and
   signed OTA under power loss. QEMU already demonstrated signature rejection,
   staged boot and rollback but cannot prove RF, I²C or real flash.
5. Cloud runner/D1 provisioning, real endpoint/token, eFuse operations,
   flashing, controller and heating trials are all separate approvals.
   No ongoing workflow cadence or monitor is configured.

Earlier scan and measurement-only handoff: [5e3f66d](https://github.com/gaz876/smarttherm-room-sensor/tree/5e3f66d5f7146ab81b9c0d0ea8372d98318f8f33).
