# SmartTherm telemetry laboratory boundary (not enabled)

These files are not in the ESP-IDF component list and do not open a
connection, write flash, or configure a provider. The default firmware
does not run the queue, MQTT, web provisioning, or a cloud uploader.
The ESP-IDF build compiles the generic queue source but the standalone
measurement profile does not instantiate it. This stage preserves the
working sensor and network-safety boundaries.

Run on Linux with C11 cc, UBSan and Node 24:
`sh experiments/telemetry/run_host.sh`. The online API in the Worker is
exercised as a function with synthetic HTTPS Request objects and real
in-memory SQLite. No workerd or actual Cloudflare endpoint is used.
The compiled C wire format is checked against the exact Worker projection.

Source-derived, not guessed: the controller sources enumerate `BoilerT`,
`RetT` (when advertised), `Modulation`, `Flame` and `CH`. The ArduinoHA
fork constructs `aha/<id>/<id>_<suffix>/{stat_t,avty_t}`. A running
controller's version, ID, field availability, MQTT QoS, retain flag and
publication cadence are not known. No pressure, pump, flow-rate or
fault string is inferred. CH is a state bit, not a pump measurement.
No writes or command-topic subscriptions. Per-field live online plus a
fresh state, trusted session generation and a finite expiry are required.
Retained state/online never establish freshness; negative availability
can invalidate. A stable value not republished expires by design. Offline
cache is authorized by the future owner/broker; topic matching alone is
not authentication. False and zero are distinguished from unavailable.
Sources: [author controller](https://github.com/Evgen2/SmartTherm/blob/ac0af49b918fd7ddd47b15815f2220710e2ba1b0/src/SD_MQTT.cpp),
[author ArduinoHA library](https://github.com/Evgen2/arduino-home-assistant/tree/44bc145e5cd69767d51b8e83ad8b8efb15a5ce76/src).

The queue uses monotonic 60 s samples (no synthetic catch-up), 60 volatile
records, drop-oldest accounting, one in-flight copy, capped retry, explicit
auth hold and per-sequence ACK. The firmware/transport layer must supply
authenticated ready state and correctly classified responses, transport
deadlines, CSPRNG boot ID and same-owner semantics. OFF clears pending
samples and blocks new admissions without accepting a stale receipt into a
new session. Already-started I/O must end under a hard transport deadline.
No retry of MQTT control samples through this queue.

The Worker candidate is single-device and disabled without an explicit
flag, a secret and D1 binding. Accepts a bounded closed schema, preserves
per-boot monotonic timestamps without pretending wall time is synchronized,
uses server receipt time and deduplicates retained IDs; mismatched duplicate
body refuses. Keeps at most 10,080 accepted rows, a count cap rather than
a time TTL or privacy/retention guarantee. Separate authorized D1 reads;
no report or control endpoint. Real Workers/D1 policies, quotas and artifact
retention need design review before any approved deployment. The mock
compares tokens with Node's constant-time function; deployed Worker uses
Cloudflare's `subtle.timingSafeEqual`. No credentials or real data are
included.

Official references: [ESP HTTP Client](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-reference/protocols/esp_http_client.html),
[Workers Web Crypto](https://developers.cloudflare.com/workers/runtime-apis/web-crypto/),
[D1 prepared statements](https://developers.cloudflare.com/d1/worker-api/prepared-statements/).
