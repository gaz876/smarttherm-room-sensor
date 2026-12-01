# Isolated broker lifecycle fixture

Derived from the verified sensor-gate fixture. Test-only loopback broker, synthetic peer credentials and simulated SHT40 data. Two native runs in a persistent task. Readiness is observed in the native loop callback; stop closes admission and invalidates grants before retirement. The fixture checks socket closure, generation change, stale data rejection and the six existing exchange rounds. No LAN, hardware or production startup. Target qualification pending.
