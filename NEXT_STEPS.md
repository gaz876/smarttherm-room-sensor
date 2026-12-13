# Next acceptance gates (no automatic continuation)

1. Accept software results in the dedicated lab branch. Do not enable
   plaintext MQTT on the ordinary LAN, WAN, VPN or in any routed/shared
   bridge that has not passed independent isolation checks.
2. With separate owner permission, configure only the dedicated isolated
   zones and two test peer addresses, then prove the deny/allow matrix
   separately for IPv4/IPv6 before commissioning protected identity.
3. On an isolated ESP32-C3 bench without heating, check actual RF, DHCP,
   device identity/protected storage, trusted Routerich isolation, longest
   observed SmartTherm discovery payload and the installed application's
   exact clean-session credentials and state topics.
4. Before permitting any real temperature frame to participate in heating,
   independently verify the installed controller's stale/absent-sensor
   fallback. Source pin fails this admission check. No code change to
   the controller or algorithm is authorized; never simulate fallback by
   sending fake zero temperatures.
5. Native target QEMU, real physical RAM/stack under concurrent Wi-Fi,
   MQTT, web/HTTPS and OTA, and real Cloudflare deployment are different
   acceptance stages. Workflows are manual-by-relevant-public-push only.

[MQTT specification and OpenWrt plan](docs/MQTT_COMPAT_RU.md).
[Previous program/OTA checkpoint](https://github.com/gaz876/smarttherm-room-sensor/tree/261530f3cef9623b1aad554b185eea7a0bedc9f5).

[Итоговый допуск и аппаратная последовательность](docs/FINAL_LAB_RU.md).
