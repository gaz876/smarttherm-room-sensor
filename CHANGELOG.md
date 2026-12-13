# Changelog

## 2026-12-13 — controller age audit and offline handover

- Verified stale input in pinned upstream selectors with a synthetic clock.
- Tested the exact ArduinoHA serializer/receiver; corrected lab-only P3
  integer encoding. Removed dormant external MQTT heater command code.
- Added bounded streaming discard for retained, own-device discovery.
  No additional clients, command publication or retained store.

## 2026-12-13 — isolated SmartTherm MQTT/TCP compatibility

- Added one-peer, explicitly commissioned TCP profile, bounded wire adapter,
  actual STA-only bind and isolated deployment checklist.
- Corrected ArduinoHA shared availability/OT observations in the retained
  TLS client path without enabling plaintext fallback.
- Kept heating publication impossible in the supported runtime; verified
  source-derived fresh sample round trip only in synthetic fixtures.
- Added native simultaneous-load profile and size build; signed OTA
  geometry and safety checks are unchanged.

## 2026-12-13 — opt-in network and native OTA qualification

- Confirmed the QEMU ADC2 pre-main block and added an emulator-only fixture.
- Joined the existing protected AP owner to SDK transport, added explicit
  USB-only protected commissioning, Russian mTLS panel and external TLS MQTT.
- Added independent credential-gated HTTPS delivery and signed inactive-slot
  OTA/rollback. Synthetic CI key is not a real signing identity.
- Added defensive native broker TLS pre-auth and cleanup candidates; no
  local LAN broker is started or accepted as SmartTherm-compatible.
- No station/controller, eFuse, equipment or cloud changes.

## 2026-12-13 — standalone C3 laboratory handover

- Preserved the native broker disconnect experiment and the integrated
  single measurement owner. No change to a controller or heating logic.
- Added conservative serial measurement-task resource monitoring to
  the lab-only C3 profile, and a bounded disabled telemetry queue.
- Added offline SmartTherm boiler projection, wire serialization and
  synthetic Worker/SQLite receiver tests; future runtime remains disabled.
- Added exact bundle-integrity and flash-map validation and Russian guidance.
- No network activation, no Web OTA, no real device or cloud changes.

[Archived changelog](docs/history/CHANGELOG-20261202.md).
