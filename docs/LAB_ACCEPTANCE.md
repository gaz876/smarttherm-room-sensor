# Acceptance matrix — laboratory stop

| Requirement | Evidence | Still required |
|---|---|---|
| SHT40, correction, persistent settings, recovery | Existing host measurement/NVS/I²C fault tests and target compilation; only measured profile shipped. | Real I²C wiring, analog reference accuracy, unplug/recovery and reboot persistence on the selected board. |
| Wi-Fi, AP and no unintended AP | Existing fail-closed STA/store and APSTA/HTTP lifecycle fixtures. Lab binary leaves Wi-Fi disabled. | Reviewed identity/trust bootstrap, real Security 2 browser interop, DHCP and reconnect/no-AP on actual Wi-Fi. |
| MQTT modes | Independent native broker protected start/session binding/retirement fixtures passed. Existing integrated capture gate is separately tested; broker not admitted into default app. | Real authenticated mode switch, ESP-MQTT external client integration, maintained dependency/ACL audit, sustained broker/resource margins and stale protection. |
| SmartTherm and Buderus | Author-source-derived topic projection, synthetic offline no-command tests and C/JSON cross-check. | Exact installed-controller compatibility, observed topic/cadence and native session/availability gates; isolated stale-control fail-safe. |
| Russian setup and web diagnostics | Existing disabled Russian UI and offline view model, no network listener. | Secure runtime UI, display and controls reachable on owner-approved isolated LAN/AP, browser auth and state/diagnostic flow. |
| Cloud/queue | 60 s offline queue in C, bounded retry and disclosure boundary; mock Worker + SQLite idempotence/caps. | Low-priority ESP-IDF HTTPS worker with deadlines, trusted clock/TLS, actual router-outage tests and secure web opt-in. Cloud not deployed. |
| Secret storage | Existing protected Wi-Fi store candidate using approved pre-provisioned material; no keys in artifact. | Actual device security state and provisioning; authenticated secret lifecycle for broker, web and cloud. Do not enable auto-eFuses. |
| OTA | Offline artifact digest/map check and OTA admission model, no flash writes. | Geometry, two slots plus rollback, signed OTA endpoint, partial update and boot trial validation on hardware. |
| RAM, flash, stack and reliability | Linker sizes and standalone boot observations are separate; no network workload in this binary. | Wi-Fi, MQTT, TLS, UI and power-cycle worst-case fragmentation, queue and task stack limits. |

No controller/boiler connection, hardware flash, eFuses, Cloudflare resources,
keys, paid services or automation were used. Authorization required separately:
physical flashing, permitted read-only controller observations, use of any
network credentials/keys or production endpoints, cloud provisioning or release,
any storage migration/security provisioning, and real heating-adjacent testing.
