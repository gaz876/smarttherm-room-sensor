# SmartTherm Room Sensor — isolated MQTT/TCP compatibility

**Final gate:** [controller audit and hardware plan](docs/FINAL_LAB_RU.md).
MQTT is not admitted as a heating input. Network profiles are telemetry-only;
the standalone hardware image is measurement-only. No automatic continuation.

Current firmware checkpoint: [`2f3d305d`](https://github.com/gaz876/smarttherm-room-sensor/tree/2f3d305d2d5b242ce5a813dab90ceda676554537),
[final C3 CI and offline artifact](https://github.com/gaz876/smarttherm-room-sensor/actions/runs/49106454692).
The host source probes cover three upstream SmartTherm snapshots and the
pinned ArduinoHA + PubSubClient stack. Final C3 CI: PASS, signed app
1,183,744 B, OTA spare 258,048 B (17.9%), linked DRAM 142,478 B (44.34%),
QEMU minimum internal free 122,080 B observed (load marker 123,860 B),
measurement stack minimum 2,488 B. Artifact verified by SHA-256; QEMU only.
The original qualification below
remains historical evidence for the preceding code checkpoint.


Continuation from
[261530f](https://github.com/gaz876/smarttherm-room-sensor/tree/261530f3cef9623b1aad554b185eea7a0bedc9f5)
on `lab/compat-mqtt-20261213`. Earlier signed OTA/ADC2 proof stays intact.
This is a commissioned laboratory profile, not a deployment to heating.
The controller, its firmware, cloud and real Routerich/OpenWrt were untouched.
No credentials, personal data or production configuration were imported.

## Implemented and bounded

- Optional MQTT 3.1.1 TCP compatibility listener; default off, protected
  explicit isolated record, exact live STA BSSID/local IPv4/interface and
  permitted remote controller IPv4. No default, wildcard or IPv6 listener.
  Single MQTT client, bounded frame and fixed output, no queued writes,
  no persistent session/retained/discovery store. Scope/close timers and
  cache generation keep old data unavailable after link loss or restart.
- Uses source-derived clean CONNECT with authenticated user/password and
  exact shared availability Will. Only explicitly allowed telemetry is
  projected; a command-looking publish, cross-controller topic or wildcard
  cannot produce an action. External ESP-MQTT remains TLS-only, gains exact
  shared availability/OT filters; replay policy stays stricter for that path.
- Actual public PID code lacks a verified age cutoff for the last accepted
  MQTT temperature. Runtime isolated adapter never publishes any heating
  command. Synthetic fresh sample encoding/subscription is demonstrated
  only in tests; dead/old samples or stale sessions are denied. Requires
  validation of the installed controller's fallback for live heating.
- [Source contract, bounds and Routerich/OpenWrt isolation plan](docs/MQTT_COMPAT_RU.md).
  The public controller can log its own plaintext broker password on serial;
  no real serial log requested. Packet contract reconstructed from author
  sources pins; actual controller version and discovery size not inferred.

## Tests and footprint

Host tests: strict bounded authenticated MQTT framing, retain/Will, negative
ACL, packet limits, SUBACK and disconnect; per-field/shared availability and
OT loss; source-derived temperature freshness; actual C3 socket adapter
compiled with typed socket/FreeRTOS doubles (partial reads, exact bind and
IPv4, no bind fallback, credential refusal, timeout/revocation, no test
password in logs). No real listener in the host adapter test.

- [First target and native synthetic service-load CI](https://github.com/gaz876/smarttherm-room-sensor/actions/runs/49101689934)
  PASS for e2fc82eaa1e9fd7e99ea70bc456e6821b8b4ed3d. Stock and
  compatibility MQTT linked under the opt-in lab profile. The exact
  signed binary shrank from 1,314,816 B to 1,183,744 B with the size
  profile (unchanged 0x160000 per slot): 258,048 B free (~18%, before
  extra generated TLS fixture certificates). Static DRAM 142,614 B.
  QEMU finished native OTA tamper rejection/rollback and 128 synthetic
  MQTT, measurement, web and cloud policy/spool cycles. No live socket
  TLS exercise in this first run. First workload free heap low-water
  207,872 B; largest 114,688 B. Synthetic login/password did not appear
  in device output.
- Added real private IPv4 loopback mTLS workload while OTA verification
  and policy/core work are active. First attempt
  [49102110091](https://github.com/gaz876/smarttherm-room-sensor/actions/runs/49102110091)
  stopped at a guard using a nonexistent IDF 6.1 Kconfig symbol. Corrected
  to the pinned mbedTLS native server capability. No old profile was
  rebuilt merely to repeat a success.
- [Final concurrent QEMU CI 49102306315](https://github.com/gaz876/smarttherm-room-sensor/actions/runs/49102306315)
  PASS for f36eabdfa08612c486a729f7646730ba9d9f2109. Actual C3 SDK mTLS
  exchanges stayed on 127.0.0.1, with NIC disabled and disposable
  certificates. Client without certificate refused; two fake HTTP
  status/telemetry routes returned 200/204. The successful exchange
  observed native signed OTA active (`overlap=1`); the 128 MQTT/telemetry/
  admin-policy cycles, running measurement task and staged OTA/rollback
  completed. Corrupt image refused, valid image selected, unhealthy trial
  not confirmed and reverted. Source-derived wire receipt sent only
  synthetic valid temperature; session reset and stale masks checked.
  The credential-needle check passed again. Target built the real socket
  adapter; the host SDK/socket doubles tested its bind and traffic lifecycle.
- Final signed binary still 1,183,744 B, 258,048 B free (~18%), static DRAM
  142,614 B. Lowest observed internal heap in QEMU 123,956 B. During the
  logged overlap a largest block of 98,304 B was observed; minimum measured
  room measurement stack reserve across the target logs 2,488 B. No
  repartitioning, TLS weakening or signing-policy change for the size
  profile. Resource results belong to the synthetic system, not real RF/TLS
  loads. Actual ArduinoHA peer, firewall acceptance, physical SHT40 data,
  live mTLS web assets/Cloudflare and installation acceptance are unverified.

No automatic monitoring, no real firmware artifact or credentials published.
A separate board/blank media, professionally verified isolation, exact
matching peer, secure commissioning and leave-heating-alone first check
require explicit permission. See [NEXT_STEPS.md](NEXT_STEPS.md).
