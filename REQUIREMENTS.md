# SmartTherm Room Sensor acceptance contract

Standalone ESP32-C3 + SHT40 room sensor. The SmartTherm controller, its firmware,
the boiler and heating algorithm are out of scope. See the [archived original
requirements](docs/history/REQUIREMENTS-20261202.md) for all existing items.

| Area | Acceptance requirement |
|---|---|
| Measurement | Temperature and humidity every 10 s by default, configurable interval, temperature-only correction, persistent settings, CRC validation, explicit invalid/stale, bounded I²C recovery. |
| Wi-Fi | Protected initial phone AP enrollment, persistent credentials and configuration, DHCP/static options, manual BOOT setup where supported and indefinite bounded-backoff STA recovery; no spontaneous AP. |
| MQTT | Separately authorized local broker and external broker client modes; authenticated ACLs, bounded sessions/queues, no stale replay. Author protocol evidence and actual installed controller compatibility are separate. |
| Boiler | Read-only allowlist of genuinely available Buderus/SmartTherm telemetry with per-field freshness, quality and missing state. Never control boiler. |
| Local web | Russian responsive configuration/diagnostics; authorized access and confirmations for disruptive actions. |
| Cloud | Opt-in only, dedicated bounded HTTPS worker on 60 s cadence; bounded offline queue, CA/hostname validation, no effect on sensing, local MQTT or heating. Device ingest and authorized history read are separate. |
| Storage | Protected per-device credentials, no embedded secrets, fail closed. No irreversible provisioning without approval. |
| Browser OTA | Local authenticated upload; signed compatible image, streamed bounds/hash, distinct safe inactive slot and verified-boot rollback. No automatic updates. |
| Runtime | Measured flash, static RAM, minimum/free/largest internal heap, per-task stack margins, watchdog, concurrency and recovery under worst admitted simultaneous load. |
| Acceptance | Host and target evidence, exact artifacts and SHA-256, separate physical acceptance. Never connect to heating until stale-data fail-safe is observed. |

CI must be synthetic, least privilege and pinned. Do not copy real Wi-Fi/MQTT
or account details into Git. No device action, cloud provisioning or paid
resources without separate explicit approval.
