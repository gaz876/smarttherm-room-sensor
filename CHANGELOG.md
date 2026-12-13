# Changelog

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
