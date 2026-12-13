# Next gates (no automatic continuation)

1. Owner-approved isolated hardware test of the **measurement-only** artifact:
   [Russian runbook](docs/LAB_FLASH_RU.md). Verify wiring, reference readings,
   safe I²C failures/recovery and realistic serial heap/stack values.
2. Isolate remaining firmware integration: audited protected provisioning
   bootstrap and authenticated Russian UI without weakening fail-closed defaults.
   Admit exact maintained MQTT dependencies, qualify broker/client mode and
   disconnect/reconnect, queues and full-load resource margins before LAN.
3. Before any heating use, owner-approved minimal installed firmware/topic
   evidence and receiver stale-temperature fallback on an isolated bench.
   Retained MQTT frames cannot stand in for freshness. No controller code change.
4. Only after independent local MQTT qualification, connect the offline
   telemetry modules to a protected HTTPS worker with secure storage and UI opt-in.
   Credentials and deployment/quotas require separate authorization.
5. The current flash table has no OTA pair. Confirm actual flash geometry and
   fair slot margins before designing migration. Then separately qualify signed
   OTA, authenticated upload, validation, interruption, reboot and rollback.
   No device programming or eFuse change as part of this checkpoint.

Prior pending branches are evidence/candidates, not merge instructions.
[Archived continuation history](docs/history/NEXT_STEPS-20261202.md).
