# Captain Voice

A standalone voice assistant for the **M5Stack Chain Captain**, using C++/M5Unified and OpenAI Realtime. After USB setup, it connects directly over 2.4 GHz Wi-Fi and works on battery.

![The assistant running on a Chain Captain](docs/device-screen.png)

## Controls

| Button | Action |
| --- | --- |
| Hold OK | Speak; stops an answer immediately if one is playing |
| Release OK | Send your recording |
| Left / PREV | Start a new conversation |
| Right / NEXT | Cycle mute and four volume steps, shown by the speaker icon |
| Hold Left + Right for over one second | Open Wi-Fi setup |
| Power, short press | Turn on |
| Power, double-click | Turn off |

A short rising chime plays when a voice session becomes ready, including reconnects and New chat. It follows the selected volume (mute is silent), yields immediately to OK, and uses local audio with no API request.

The side buttons' individual actions happen on release. A combined press suppresses both actions, so opening Wi-Fi setup does not reset the chat or change the volume.

The firmware checks audio power and codec configuration and warms the output with 1.2 seconds of clocked silence while Wi-Fi and the voice session connect. When both audio and the session are ready, the cue starts alongside **Hold OK to talk**. The UI remains responsive during warm-up. A failed speaker start is retried; it does not consume the pending cue. Silent warm-up stops after 30 seconds if the network is still unavailable, and resumes when a session becomes ready.

The screen shows a flat animated voice bubble, large Noto Sans Semibold type, and only the instructions relevant to the current action. The top-right icons show Wi-Fi signal and battery level; a bolt indicates charging. Battery level is estimated from the measured battery voltage. The bottom controls identify New chat and volume.

## Install

Required: a Chain Captain, USB **data** cable, 2.4 GHz Wi-Fi, Python 3.10+, Git, and Make. On macOS, install Apple's command-line tools (`xcode-select --install`) if needed. Setup downloads a project-local Arduino toolchain; allow several GB of disk space. When available, `uv` prepares an isolated Python 3.13 environment automatically.

1. Open a terminal in this source folder.
2. Copy `.env.example` to `.env` and set all three values:

   ```dotenv
   OPENAI_API_KEY=your-project-api-key
   WIFI_SSID=your-network-name
   WIFI_PASSWORD=your-network-password
   ```

   For an open Wi-Fi network, keep the `WIFI_PASSWORD=` line with an empty value. Create the key at [OpenAI API keys](https://platform.openai.com/api-keys) and enable [API billing](https://platform.openai.com/settings/organization/billing/overview). Optional `OPENAI_MODEL` and `OPENAI_VOICE` settings default to `gpt-realtime` and `marin`.
3. Connect USB. If the uploader cannot connect, hold Power until the green LED flashes to enter download mode. Use a brief power press for normal startup.
4. Run:

   ```sh
   make install
   ```

The installer validates local settings, builds the firmware, verifies the image headers declare 16 MiB flash, uploads it, and provisions the complete Wi-Fi/API configuration over USB. The supplied network is added or updated and made preferred; other saved networks remain. Setup uses the explicit local configuration and requires no particular firmware, editor, or app on the device. The screen appears before Wi-Fi or API connection completes. Once it says **Hold OK to talk**, USB can be disconnected.

If multiple Espressif devices are attached, supply a port:

```sh
make install PORT=/dev/cu.usbmodem101
```

Use the port listed for your own device. Close other serial terminals and flashing tools before uploading.

## Add or change Wi-Fi from your phone

1. Hold **Left + Right together for over one second**, then release. This works even while the Captain cannot connect.
2. Scan the Captain's **join Wi-Fi QR code** with your phone's camera and accept the join prompt. It includes the setup network and password; no typing is needed. Your phone can remember this network for future setup sessions.
3. A setup page may open automatically. Otherwise, visit **http://captain.local/**. The screen shows **1. Scan QR code**, the join QR, **2. Visit captain.local**, and **(OK to exit)** in the same semibold sans-serif type, with space at the screen edges. The same join QR stays on screen throughout setup. This temporary network has no internet; stay connected to it while configuring. **http://192.168.4.1/** is also available as a fallback.
4. Scan nearby networks or enter a Wi-Fi name manually. Add, rename, update passwords, choose a preferred network, or forget entries. Leave the password blank when editing to keep its saved value; select **This network has no password** explicitly for an open network.
5. Tap **Done & connect** on the page, or press **OK** on the Captain. Setup Wi-Fi closes and the assistant connects using the saved list.

Up to eight networks are saved in the device's nonvolatile flash. Changes are committed immediately and survive power-off, restart, and ordinary firmware updates. Resetting a conversation does not affect them. The device tries visible saved networks in preference order, followed by hidden/not-yet-visible saved networks, and retries automatically if none connect. Forgetting the last entry leaves an explicitly empty list.

Voice is paused during setup; reconnecting starts a new conversation. Holding both side buttons again also closes setup; it closes automatically after ten minutes without a page request. The password-protected setup network is otherwise off. The page serves entirely from the Captain, with no downloads or external resources; it lists no saved passwords and provides no API-key interface. It supports ordinary 2.4 GHz password/open networks, rather than company username/certificate authentication or an internet-provider sign-in page.

`captain.local` uses mDNS on the setup Wi-Fi, with the local DNS responder retained for captive-portal discovery. No public domain registration or internet service is involved. Use the printed `http://` address; the setup server serves local HTTP. Both name services stop when setup closes.

For your own iPhone hotspot, enter the iPhone's device name and hotspot password manually, finish setup, then enable the hotspot with **Allow Others to Join** and **Maximize Compatibility** where available. See [Apple's hotspot guidance](https://support.apple.com/en-us/119837).

## Development

```sh
make setup          # Prepare local tools without touching the device
make build          # Compile; no API key required
make flash          # Upload an existing build
make provision      # Apply .env settings and restart
make status         # Boot, display, battery, Wi-Fi and audio diagnostics
make networks       # Saved Wi-Fi names and preference (no passwords)
make wifi-setup     # Open the same local setup mode over USB
make wifi-done      # Close setup and reconnect
make reboot         # Restart without changing saved settings
make reset          # Start a new conversation
make test           # Sanitized C++ checks and configuration tests
make fonts          # Regenerate the committed antialiased font data
make sounds         # Regenerate the original ready chime
make capture        # Save the real 240x240 LCD to docs/device-screen.png
```

`make tone` plays a brief local speaker tone. `make mic-test` captures two seconds and prints the sample count, peak, and RMS; speak near the microphone while it runs. Diagnostic capture is not saved or sent to the API. `make speak-test` requests a brief spoken response and uses API billing.

UI previews do not invoke the API:

```sh
.venv/bin/python scripts/device.py preview listening
make capture
```

States include `idle`, `listening`, `thinking`, `speaking`, and `offline`. A preview lasts five seconds. Use previews while idle.

### Optional flash snapshots

Snapshots are separate from installation. To save the complete 16 MiB device flash:

```sh
make backup BACKUP=work/device-backup/my-snapshot.bin
```

The reader uses resumable chunks, checks the device's MD5 for each chunk, and saves a final SHA-256 checksum. Cached chunks are checked against the connected device before reuse. Choose a new output name for a new snapshot. To restore an explicitly selected snapshot, enter download mode and run:

```sh
make restore BACKUP=work/device-backup/my-snapshot.bin
```

Restore overwrites the device's whole flash with that snapshot, including its settings. Snapshots may contain credentials and are private files.

## Startup and audio

`BoardStartup.h` explicitly enables the PM1 peripheral rail, wakes the I/O expander, blanks the backlight, and powers/resets the LCD before display initialization. The build fixes the board identity to Chain Captain; startup does not depend on sensor autodetection or retained peripheral settings. The startup path uses the same internal I2C controller as M5Unified, retries wake-up, and allows the I/O expander to apply each register write before the next read. Early boot messages and `make status` report the reset reason and display initialization state.

Audio startup also establishes the IOE1 pin 5 power output with write settling. Before playback, the app checks that power output and reads back the codec's clock, analog power, and DAC configuration. `make status` reports `audio_prepared`, `last_speaker_ready`, and `ready_chime_failures`; the latter counts failed initialization/queue attempts that left the cue pending for a retry. `session_ready_ms`, `ready_chime_ms`, and `ready_screen_ms` show the API, sound, and screen timing within the current boot. A cue counter alone shows that audio was scheduled and does not prove audible output.

The network runs on core 0. The UI, buttons, and audio scheduling run on core 1. Audio is signed little-endian 24 kHz PCM16 mono, captured in 20 ms frames and played in 80 ms blocks. Microphone buffers requeue on the capture task, so display rendering does not schedule recordings. The playback ring uses 3 MiB of PSRAM. Recordings stop after 30 seconds; taps under 120 ms are ignored.

Holding OK stops local playback, cancels an active response, and truncates the API conversation item to the heard portion. Turn metadata prevents late audio from an interrupted response entering a later turn. Reset creates a new API session. Conversation context is also lost on power-off or reconnection; sessions renew while idle after 55 minutes. The assistant has no external tools or live web access.

USB provisioning reads local `.env` settings. Credentials are stored in device NVS; networks added from a phone stay on the device and are not written back to the computer. They are never compiled into firmware or logged. The join QR contains only the Captain's setup-network credentials; the local setup URL is printed underneath. TLS validates the certificate and hostname using the bundled trust store and an NTP-synchronized clock. Ordinary talk-button audio is sent to OpenAI. The microphone is stopped while idle. Device NVS and full-flash snapshots are not encrypted.

## Hands-free activation

This version uses hold-to-talk. Hands-free operation can use the **same Realtime API** in two stages:

1. A local wake-word model listens while idle. Espressif's [WakeNet](https://docs.espressif.com/projects/esp-sr/en/latest/esp32s3/wake_word_engine/README.html) supports ESP32-S3. A particular phrase such as “Hey Captain” needs a matching or custom-trained model; it is not just a prompt setting. See [Espressif's customization process](https://docs.espressif.com/projects/esp-sr/en/latest/esp32s3/wake_word_engine/ESP_Wake_Words_Customization.html).
2. After activation, stream speech to Realtime and enable [server or semantic VAD](https://developers.openai.com/api/docs/guides/realtime-vad) to detect when the speaker finishes.

WakeNet expects 16 kHz PCM; this assistant currently streams 24 kHz PCM. A wake-word implementation would add an idle capture/inference path, resampling or rate switching, and model storage. Continuous microphone/inference operation also increases battery use. This app currently switches the codec between microphone and speaker; detecting a wake phrase during speaker playback would additionally need a full-duplex audio path and echo cancellation.

## Troubleshooting

- **Dark screen after power-on:** use a brief Power press for startup; holding it can enter download mode. Connect USB and run `make status`. `board_prepared` and `display_ready` help distinguish display initialization from network issues. The display should work without a network connection.
- **No USB port:** use a data cable, close other serial tools, and enter download mode for recovery.
- **Wi-Fi does not connect:** check the 2.4 GHz network settings in `.env`, then run `make provision`.
- **Waiting for the clock:** allow outbound NTP; secure API connections wait for a valid clock.
- **API connection or billing error:** check the project key and API credits. After correcting the issue, press New chat or run `make provision` if settings changed.
- **Quiet audio:** inspect the volume icon and cycle the right button. Use `make tone` and `make mic-test` for local diagnostics.

## Source map and references

- `voice_assistant.ino`: controls, audio, telemetry, USB commands.
- `BoardStartup.h` / `Board.h`: deterministic board and display startup.
- `ButtonChord.h`: side-button release actions and hidden setup gesture.
- `WifiQr.h`: escaped Wi-Fi join QR payload.
- `PortalAddress.h`: shared local hostname and URL for the screen and portal.
- `WifiProfiles.h` / `WifiProfilesJson.h` / `WifiStore.cpp`: validated profiles and atomic NVS list storage.
- `WifiSetup.cpp` / `PortalPage.h`: network selection, temporary access point, local DNS/HTTP setup page.
- `AssistantUI.h` / `UiFonts.h`: UI and antialiased Noto Sans glyphs.
- `Realtime.cpp`: Wi-Fi, TLS WebSocket and Realtime events.
- `AudioRing.h` / `TurnGate.h` / `Shared.h`: bounded audio buffering and cross-task state.
- `assets/fonts/`: font source and SIL Open Font License.
- `ReadyChime.h` / `ReadyCueGate.h` / `assets/audio/ready.wav`: original startup sound and one-cue-per-session scheduling.

References: [Chain Captain hardware](https://docs.m5stack.com/en/chain/Chain_Captain), [official UI demo](https://github.com/m5stack/M5Chain-Captain-UserDemo), [M5Unified](https://github.com/m5stack/M5Unified), [Realtime audio and interruption](https://developers.openai.com/api/docs/guides/realtime-conversations), [third-party licenses](docs/THIRD_PARTY.md).

Application code: MIT; dependencies and fonts retain their own licenses.
