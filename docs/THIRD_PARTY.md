# Third-party components

Dependencies are downloaded into ignored local folders, not vendored into the source tree.

- [M5Unified](https://github.com/m5stack/M5Unified), MIT; commit `fb20bf98cf73416bf15e004cd4b2237972900f7d`.
- [M5GFX](https://github.com/m5stack/M5GFX), MIT and component-specific licenses; commit `504242a08f9f0518455596316cd83e92c66aeb10`.
- [arduinoWebSockets](https://github.com/Links2004/arduinoWebSockets), LGPL-2.1; commit `1c77130ce7aa299a20a4d72b75cd371c6f711fad`. Firmware is distributed with source and a reproducible build, allowing replacement of this library.
- [ArduinoJson](https://github.com/bblanchon/ArduinoJson), MIT, 7.4.2.
- [Arduino CLI](https://github.com/arduino/arduino-cli), GPL-3.0, 1.6.0, build tool only.
- [M5Stack Arduino ESP32 core](https://github.com/m5stack/M5Stack), 3.3.10; incorporates Arduino-ESP32 and ESP-IDF with their respective licenses.

Wi-Fi setup uses the WiFi, WebServer, DNSServer/AsyncUDP, ESPmDNS, and Preferences components supplied by that pinned core. WiFi and WebServer carry LGPL-2.1-or-later notices; Preferences carries Apache-2.0; the ESPmDNS wrapper carries MIT. Their source is supplied with the reproducible local toolchain. The setup page and profile/gesture code are original application code; no additional provisioning library or hosted service is used.

`firmware/voice_assistant/TrustBundle.h` contains the Mozilla trust store distributed by [curl](https://curl.se/docs/caextract.html), retrieved on 2026-11-29 and converted using Espressif's Apache-2.0 `gen_crt_bundle.py` supplied by the pinned Arduino core. Mozilla certificate data is licensed under [MPL-2.0](https://www.mozilla.org/en-US/MPL/2.0/). The compact bundle contains subjects and public keys for 118 roots. TLS validates the server chain and hostname; no insecure fallback is enabled.

The UI uses Noto Sans Semibold from the [official Chain Captain demo](https://github.com/m5stack/M5Chain-Captain-UserDemo), revision `d73c3b2b0201f832db9a2338b01147b0c45e0d42`. The original font and SIL Open Font License 1.1 are in `assets/fonts/`; antialiased display glyphs are regenerated with `make fonts`. The demo's pastel surfaces, rounded controls, icon placement, and explicit board startup sequence informed this implementation. Demo source is MIT licensed; font data remains under its included SIL license.
