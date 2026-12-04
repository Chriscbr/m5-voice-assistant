# Validation

Firmware 0.3.4, checked on 2026-11-30 with a physical M5Stack Chain Captain (ESP32-S3 revision 0.2, 16 MiB flash, 8 MiB PSRAM).

## Automated checks

- Pinned Arduino CLI 1.6.0, M5Stack ESP32 core 3.3.10, and library revisions in `scripts/toolchain.py`.
- Cross-compilation succeeds. Both bootloader and application headers declare 16 MiB flash; the application fits its 6 MiB partition.
- The board identity is fixed to Chain Captain; startup does not need sensor autodetection.
- AddressSanitizer / UndefinedBehaviorSanitizer checks cover 100,000 randomized ring-buffer operations, overflow rejection, interrupted-turn races, startup from zeroed and 100 randomized peripheral register states, delayed application of expander writes, every I2C-operation failure in LCD/audio power setup, codec configuration readback, font bitmap bounds, and ready-cue deduplication/mute/busy/retry behavior.
- Python provisioning tests require explicit API/Wi-Fi fields, allow an explicitly empty open-network password, enforce SSID byte limits, and reject invalid model identifiers. Setup does not read installed firmware or device credentials.
- Source and firmware image checks confirm the project API key is absent from them.
- Additional sanitized C++ checks cover the strict >1-second side-button chord, single-button release behavior, chord suppression, timer wrap, profile add/rename/delete/preference, limits and malformed input, password retention, JSON flash round-trip, an authoritative empty list, public responses with no saved passwords, and Wi-Fi QR escaping/capacity. Eight Python configuration checks pass, including Wi-Fi password validation.
- The embedded page was exercised in a 390 x 844 browser viewport against a local API fixture: add, rename while keeping a saved password, make preferred, confirm forget, scan completion, and Done all worked. The page had no horizontal overflow. This validates the UI separately from the physical access point.

## Live checks

- Flash upload verified by the flasher's hash check.
- Device boots and reports `board_prepared=true`, `display_ready=true`.
- Display cold-start was physically confirmed by the user after unplugging USB, turning off with a Power double-click, and turning on with a brief Power press. This was verified on 0.2.1 and again during later sound testing; 0.3.4 retains the same display startup code. Software display-ready flags alone are not treated as evidence that the backlight is physically visible.
- Wi-Fi connects and the device establishes a direct validated-TLS Realtime session.
- Battery and Wi-Fi icons use live telemetry. A sampled status reported 4,190 mV and RSSI -42 dBm; volume 224 displayed four notches.
- LCD captures are checked for text clipping, readable antialiased type, icon placement, and control spacing.
- On-device ready-cue checks observed exactly one successfully scheduled cue on initial connection and one per new session, with no repeat while idle or during speech. Audio power and codec readback checks passed before playback, with zero initialization failures in the 0.3.0 run. The 520 ms cue drained in 0.569 seconds. Starting diagnostic microphone capture during the cue stopped it immediately; capture completed with 47,520 samples. Mute/busy suppression is covered by the host scheduling tests.
- After the cue and interruption checks, a live Realtime spoken response received and played all 44,400 PCM samples (1.85 seconds). Earlier user testing confirmed clear voice playback and interruption of spoken answers.
- A separate diagnostic interrupted the background warm-up, confirmed its flags cleared while microphone capture ran, captured 47,520 samples, and then started a fresh session successfully. Its cue and ready screen were again timestamped in the same millisecond.
- The user confirmed hearing all three startup notes after a full battery power-off/on with the 1.2-second clocked warm-up in 0.2.4. In 0.2.5 the same duration is overlapped with network connection setup. On-device timestamps put the startup cue 44 ms after API readiness and in the same millisecond as the ready screen; a subsequent session queued the cue 1 ms before the ready screen. The ready prompt is held until warm-up finishes if the network connects faster than the audio output.
- A cue counter alone does not establish audibility. Earlier checks only established PCM scheduling, and physical listening exposed both the missing startup cue and an insufficient 333 ms warm-up. The 0.2.4 physical check establishes the complete cue; 0.2.5's automated checks establish its updated scheduling and screen timing.
- The 0.3.0 voice regression put the initial chime 21 ms after API readiness and 1 ms before the ready screen.
- On-device NVS tests preserved the existing network, added a temporary network and rebooted, renamed it while retaining its password, changed priority and rebooted again, rejected an invalid password edit, then forgot the temporary entry and rebooted. All persisted changes and the original list were verified. Public responses contained no password fields. Temporary test entries were removed.
- An unavailable preferred test network successfully fell back to the existing saved network and established a new Realtime session.
- Physical side-button activation was observed on 0.3.0. On 0.3.1, both actual LCD QR captures were decoded with Apple's Vision barcode detector: the join code contained the expected WPA setup network and password, and the page code contained exactly `http://192.168.4.1/`. Setup frames rendered in approximately 50 ms. Credentials in private captures remain in ignored `work/`, not documentation or public screenshots.
- The user confirmed the full iPhone QR join / local setup page / saved-network flow works on 0.3.1.
- In 0.3.2 the device keeps one Wi-Fi join QR on screen, with `Then visit`, `http://captain.local/`, and `(OK to exit)` underneath. The actual LCD capture was decoded again, and its quiet zone and text placement inspected. Setup rendered in 49 ms, and the mDNS service reported successful initialization. Local-name access from the phone is awaiting the user's check. The direct IP fallback remains available.
- The current setup layout uses `1. Scan QR code`, a four-pixel-per-module join QR, `2. Visit captain.local`, and `(OK to exit)` in semibold sans-serif type. The top and bottom text are inset from the display edges, and the code retains a white quiet zone of at least four modules on every side.
- Firmware 0.3.4 was installed and its real LCD capture inspected for the added edge spacing. Apple's Vision detector successfully decoded the resized join QR from that capture.
