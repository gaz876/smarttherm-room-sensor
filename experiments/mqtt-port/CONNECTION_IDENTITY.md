# Authenticated connection identity — qualification candidate

Apply after the existing nine broker patches and listener allocation fixture patch, using the same pinned public port and upstream commits. A nonzero serial is assigned on the broker owner task only after successful credential verification. The serial is not a credential and is not supplied by MQTT peers. It must not wrap or reset on broker restart. Disconnect and cleanup invalidate the context identity; ACL also checks the socket is live. This is a loopback-only qualification change, not permission to enable a LAN listener.

The fixture checks separate sensor and receiver IDs, reconnect after DISCONNECT, active duplicate-client replacement, no reuse across broker restart and unchanged receiver association. It uses existing synthetic credentials only. It does not prove that the source identity survives routing/queueing, or bind measurement-owner data to the actual broker context yet. Boot identity, durable receiver lease, real device credential storage, cross-task cancellation and exact original SmartTherm compatibility remain separate gates. No production dependencies, configuration, firmware, deployment or OTA.

Patch anchors reconstructed against the exact public source and applied/reversed in memory. Actual git apply, compilation and QEMU run pending.
