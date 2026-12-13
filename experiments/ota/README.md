# Inert OTA admission model

Standalone C11 test only; no ESP-IDF calls, upload handler, real key,
signature implementation, flash write, partition migration or boot action.
The current measurement profile has a factory partition and no rollback
slots; the model refuses that layout. Only genuinely verified signer,
project/target, fresh authorization, distinct inactive slot and supported
rollback are eligible for a bounded, ordered stream. Completing a verified
digest and image takes the model only to REVIEW, never installation.
On interruption no prior active slot can be changed by this model.

For an owner-approved future profile connect a scoped authenticated browser
handler, pinned public signing trust, a streamed size/hash, SDK validation
of the inactive app, and a separate boot-selection step. Test power loss,
rollback/reboot and variant-specific eFuse/security settings. Do not copy
synthetic proof booleans into a production caller. See the
[ESP-IDF OTA guide](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-reference/system/ota.html).

Host check:
`cc -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=undefined experiments/ota/room_ota_admission.c experiments/ota/test_room_ota_admission.c -o /tmp/st-ota && /tmp/st-ota`.
