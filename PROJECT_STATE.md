# Project checkpoint — 2026-12-13

**Status: measurement-only lab handover, not a feature-complete image.**
No use in heating control. [Acceptance](docs/LAB_ACCEPTANCE.md) and
[Russian wiring/flashing runbook](docs/LAB_FLASH_RU.md).

## Recovery point

- Public repository default branch `main` at
  `d8d613fa09b39c26296e86e7963d49d6dc63ba17` is workflow-only for the
  application; `dev` at `02e3e2c1a0d3aed6544b83d461818ae5f0afd2e0`
  is the earlier sensor baseline. There were 19 open historical draft/
  experiment/CI PRs in the API result. None merged or closed for this stage.
- Qualification branch `ci/mqtt-port-qualification-20261129` at
  `f48b0d7932edcd80061bfbf62832972c72021394` contains a CI harness, not
  the newest integrated firmware tree. That job tested separately pinned
  source `ceadeba9a0e1692bc718aa424980b801a0f78ade`,
  the starting point for our isolated handover branch. Do not equate any
  probe workflow HEAD with its embedded source SHA.
- [Prior integrated sensor SDK target](https://github.com/gaz876/smarttherm-room-sensor/actions/runs/46565179457)
  passed at its separately pinned integrated source; the [latest native
  broker disconnect fixture](https://github.com/gaz876/smarttherm-room-sensor/actions/runs/46772843897)
  passed protected session/retirement logic in QEMU. Those are not
  final LAN, sensor hardware, or production authentication tests. No
  release or usable combined semantically complete application existed.
- The previous four journals are retained without rewriting their history
  under [docs/history](docs/history). Use this checkpoint rather than
  rescanning the long experiment logs.

## New verified evidence

- C telemetry: 60 fixed volatile records, monotonic 60 s capture, one
  in-flight owner, overflow/drop accounting, delays and auth hold,
  invalid/unavailable state, OFF and obsolete-ACK isolation. Target
  compilation, no runtime uploader. Added explicit heap/largest block and
  stack low-water log in the existing measurement owner.
- Source-derived SmartTherm telemetry projection (flow/return temperature,
  modulation, flame and CH state only); real unavailable fields remain
  absent. Strict C11/UBSan tests cover binding/freshness/retained state,
  JSON and synthetic Worker/SQLite acceptance, payload cap, duplicate or
  conflicting retry and row cap. No live broker or deployed Worker.
- Added read-only bundle integrity check and offline OTA admission model.
  They reject wrong commit/hash/chip/map, missing rollback, oversized/
  partial/out-of-order images and wrong expected digest. Current factory
  image does not support Web OTA or rollback.
- CI [first attempt](https://github.com/gaz876/smarttherm-room-sensor/actions/runs/49091564444)
  failed from a missing explicit resource probe include; [second](https://github.com/gaz876/smarttherm-room-sensor/actions/runs/49091790470)
  successfully compiled but no artifact was exported because the container
  UID could not write the runner output directory. Both root causes
  addressed without changing the existing sensor logic.

- [Final ESP-IDF 6.1.1 target CI](https://github.com/gaz876/smarttherm-room-sensor/actions/runs/49092066857)
  PASS for `180183e44eef71e12d09a683a7f5ecee25b9220f`;
  [artifact 16666134810](https://github.com/gaz876/smarttherm-room-sensor/actions/runs/49092066857/artifacts/16666134810).
  Original ZIP SHA-256 `afa204c5050b57e38b25cb4dca734b5efb0298f12ab3aa7cd399920574b49ee0`.
  Verified exact files, SDK image header, 4 MiB target flash settings, all
  hashes and factory map on a clean local extraction. Actions archive
  expires 2026-12-20 UTC; the delivered handover ZIP also includes its bytes.
- App: 947,712 bytes in a 2 MiB factory partition (about 55% free);
  bootloader: 20,624 bytes; partition table: 3,072 bytes. Linker:
  flash code 729,918 B, flash data 129,636 B, DRAM 113,164 B out of
  321,296 B (35.22%), RTC SLOW 60 B. These are static measurements,
  not heap availability with live workloads or proof of OTA fit.
- Local QEMU 9.2.2, verified Espressif archive, SDK's synthetic v0.3
  eFuse file and network disabled: exact package loaded at 0x120000,
  ROM, bootloader and early ESP-IDF startup observed. No entry into the
  measurement loop or valid SHT40 data observed before timeout; last
  message was the emulated eFuse-calibration warning. Cause not assigned
  to firmware or hardware from this alone. Dynamic heap/stack, stable
  boot, I²C recovery and measurement on this image remain unverified.

No physical ESP32-C3, SHT40, SmartTherm controller or boiler touched. No
cloud resources created, no production secrets, release, or paid service.
The lab phase stops here, with next approvals in [NEXT_STEPS.md](NEXT_STEPS.md).
