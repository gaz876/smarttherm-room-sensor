# SmartTherm Room Sensor — network integration checkpoint

Base [measurement handover 5e3f66d](https://github.com/gaz876/smarttherm-room-sensor/tree/5e3f66d5f7146ab81b9c0d0ea8372d98318f8f33).
Work stayed on `lab/network-integration-20261213`. No changes to the existing
measurement bundle, default branch, router/controller, heating logic, actual
flash, eFuse, account data or Cloudflare. No release or test private keys
published. Workflows run only on relevant pushes to this lab branch, no cron.

## Implemented and tested by component

- Protected Security 2 AP/STA startup uses the existing owner and actual
  SDK/AP driver. Reuses valid STA even if provisioning identity is absent;
  cannot silently open AP after lost WAN. On host, 22 owner preparation
  scenarios and the five existing startup modes were exercised due to the
  startup change. Added explicit offline AP commissioning client with
  two-phase proof contract and no automatic save retry; fake-client suite PASS.
- Protected HMAC-NVS service records and local USB-only first commissioning.
  Input framing/limits/receipt passed host tests. Encrypted store writes
  only vacant records after physical lease and checks bytes back. Hardware
  HMAC key, USB setup and trust first need owner authorization.
- Russian active mTLS panel with interface binding, real Origin checks,
  fail-closed auth, bounded diagnostics/settings and separate cloud and OTA
  controls. Strict host policy PASS. Full browser/certificate interoperability
  and live STA/RF not accepted solely from target compilation.
- ESP-MQTT v1.1.0 external TLS client: exact 10 authorized topic filters,
  clean session, replay freshness and default no boiler commands. Actual
  module host tested using pinned SDK types and synthetic callbacks: wrong
  SUBACK, retired or partial input and unauthorized output refusal. Broker
  endpoint, ACL, controller revision and safe fallback remain separate.
- HTTPS uploader is real bounded DNS/TLS code using fixed configured host
  and certificate/expiry validation. Independent opt-in, 60-record RAM
  spool, one in-flight request, identical retries, strict 204 ACK. Mock
  integration PASS (DNS, TLS name/partial write, rejection, expiry). No
  actual Cloudflare data plane or production state was checked.
- OTA uses signed native image validation, inactive-slot write plus readback
  SHA, separate receipt-bound boot selection, healthy state plus explicit
  acceptance, deterministic bootloader rollback. App/partition geometry is
  opt-in only. Synthetic signed test images are not delivered for flashing.
- Native local MQTT: exact legacy patched broker still bound to loopback.
  Pinned port originally could continue on plaintext if allocation for
  requested TLS failed, accepted a TLS handshake on a blocking connection,
  and had failure-path ownership holes. Two defensive patch candidates
  guard TLS configuration and fd cleanup; apply/host tests PASS. These
  do not constitute a running local LAN broker. The public controller
  uses plain WiFiClient; a TLS-only local LAN broker cannot be connected
  to that controller without an explicit decision about the interface.
  See [program boundaries and deployment gates](docs/NETWORK_INTEGRATION_RU.md).

## QEMU and exact target evidence

[Cause and independent QEMU trace](docs/QEMU_ADC2_RU.md). Earlier unchanged
binary was unblocked with a single QEMU-only eFuse calibration flag; ADC2
is not modeled by the emulator. It then reached the measurement loop,
where missing external I²C was correctly rejected.

- [Initial SDK network compile](https://github.com/gaz876/smarttherm-room-sensor/actions/runs/49099668708):
  failed because early CMake requirement lookup missed the pinned MQTT
  directory. Fixed explicit component-relative lookup.
- [Network SDK and QEMU boot](https://github.com/gaz876/smarttherm-room-sensor/actions/runs/49099909537):
  PASS at 29f3e8cc044fbd1a3382ec0c6fb3f94637976c0e. Real target linked AP,
  mTLS, cloud, MQTT and OTA. Binary 0x141000 (1,314,816 B), 0x1f000
  (126,976 B, around 9%) free per 0x160000 app slot; static DRAM 143948 B.
  Headless QEMU boot with features compiled but no credentials:
  free heap 235564 B, min 235136 B, largest 114688 B, measurement
  stack margin 2644 B. No active Wi-Fi/TLS/MQTT resource claim.
- [Initial signed OTA integration](https://github.com/gaz876/smarttherm-room-sensor/actions/runs/49100221401):
  compiled and demonstrably refused the damaged signature in native
  esp_ota_end; test hit a main-task stack overflow before second upload.
  The corrective profile uses its own 16 KiB stack and the HTTPS OTA
  configuration reserves a separate adequately sized server task.
- [Native signed OTA over three QEMU boots](https://github.com/gaz876/smarttherm-room-sensor/actions/runs/49100547830):
  PASS at df0827cdde0a9d5c51659eb13a552711291c793b. A deliberately damaged
  signature was refused by ESP-IDF, an exact intact signed image imported
  into the inactive slot, a wrong boot receipt refused, the correct receipt
  selected trial boot, and no valid SHT40 data refused confirmation.
  Explicit rollback returned to the previous valid OTA slot. Same layout
  and static sizes; low-water heap 211176 B and measurement stack margin
  2496 B observed in this no-network fixture. OTA worker margin was 12140 B
  at the printed checkpoints in the 16384 B task. These measurements do not
  certify the HTTP task with real concurrent TLS, Wi-Fi or MQTT.
- [USB commissioning](https://github.com/gaz876/smarttherm-room-sensor/actions/runs/49100446352):
  host frame and focused C3 SDK objects PASS at
  31f8c6a35c80675b4efee1dd0ba333d346d33b8c. No USB, actual eFuse, flash,
  key enrollment or encrypted runtime writes were performed.
- [Native broker TLS port objects](https://github.com/gaz876/smarttherm-room-sensor/actions/runs/49100622533):
  two clean patch applications, TLS admission host checks and both actual
  C3 port objects PASS at 5b2500800000ca5dfe07aa3abee47d22ddee8258. The
  additional isolated host ownership harness exercises failure cleanup,
  nonblocking order, pre-auth limits and no plaintext fallback without
  opening sockets. No authenticated LAN broker task or real handshake was run.

The next owner decision is how to reconcile SmartTherm plaintext MQTT with
the secure local broker requirement, without bypassing admission or changing
the controller. See [specific remaining gates](NEXT_STEPS.md).
