# ClockWeatherCYD v0.2

ESP32 CYD touch-screen clock, internet weather/air quality, optional room MQTT readings, stopwatch, and persistent brightness/settings. Four tabs on a 320 × 240 landscape display. Weather is from Open-Meteo, not a local sensor; MQTT readings are separate. Weather/air quality refresh every 15 minutes. US AQI labels are simplified: Normal 0–50, Bad 51–150, Hazard 151+.

## Hardware and dependencies

- ESP32-2432S028R / CYD with ILI9341 display and XPT2046 resistive touch. Other revisions may need different drivers/calibration.
- Arduino CLI; Arduino-ESP32 core **3.3.11**, board `esp32:esp32:jczn_2432s028r`.
- Libraries: **TFT_eSPI 2.5.43**, **PubSubClient 2.8**. WiFi, WebServer, HTTPClient, Preferences and SPI come with the ESP32 core. Touch is implemented directly; no separate touch library.
- TFT MOSI 13, MISO 12, CLK 14, CS 15, DC 2, reset -1, backlight 21. Touch CLK 25, MISO 39, MOSI 32, CS 33, IRQ 36.

## Compile

Run from this release root, with the dependencies already installed. The nested folder name must match the `.ino` filename. These flags configure TFT_eSPI without editing its global User_Setup file; Font 7 is required.

```sh
arduino-cli compile --fqbn esp32:esp32:jczn_2432s028r --build-path ./build --build-property 'compiler.cpp.extra_flags=-DUSER_SETUP_LOADED -DILI9341_DRIVER -DLOAD_GLCD -DLOAD_FONT2 -DLOAD_FONT4 -DLOAD_FONT6 -DLOAD_FONT7 -DTFT_WIDTH=240 -DTFT_HEIGHT=320 -DTFT_MISO=12 -DTFT_MOSI=13 -DTFT_SCLK=14 -DTFT_CS=15 -DTFT_DC=2 -DTFT_RST=-1 -DTFT_BL=21 -DSPI_FREQUENCY=40000000 -DUSE_HSPI_PORT' ./ClockWeatherCYD
```

This is a Bash command (including Git Bash on Windows); use the quoting syntax appropriate to your shell. `build/` is ignored. Compilation alone does not flash the board. Select the actual device port with `arduino-cli board list` before any separately requested upload; do not assume a COM port.

## Setup

1. After flashing, open the device **Settings** tab. A random 16-character password is generated on first boot and persisted. It is used for both the setup Wi-Fi AP and the browser login.
2. Join `CYD-Clock-Setup` using that password, then visit `http://192.168.4.1/settings`. Browser username: `admin`; password: the one shown on the device.
3. Enter your 2.4 GHz Wi-Fi credentials, place label, latitude/longitude, and fixed UTC offset. Defaults are deliberately neutral (0°, 0°, UTC+0), not a configured location. Save restarts the device.
4. On connection the AP turns off. Use the LAN address displayed on Settings for later edits. Leaving the Wi-Fi password blank preserves it. With saved credentials, the recovery AP starts after about one minute disconnected.

Existing NVS settings survive a firmware update, including location and browser password. Provisioning stores settings on the device, not in this repository. UTC offset is fixed; automatic daylight-saving changes are not implemented. Time is synchronized by NTP after initial weather requests. Stopwatch elapsed time resets on reboot.

### Optional MQTT

Copy `ClockWeatherCYD/config.example.h` to `ClockWeatherCYD/config.local.h` and set the broker hostname/address and two topics. Do not commit the local file. Empty defaults disable MQTT. Each topic must publish a numeric scalar (for example `24.5`); one supplies temperature and one humidity. This firmware connects without MQTT credentials on TCP port 1883; authenticated/TLS brokers require code changes. Never use public or untrusted brokers for private readings.

## Layout tuner

Open `UI_TUNER.html` with `tft-fonts.js` and `UI_TUNER_EDITOR.js` beside it. No build step or internet is required. Edit the four pages, export a complete JSON snapshot, and optionally re-import it. `cyd-ui-layout.json` is the bundled layout reference. See [UI_TUNER_GUIDE.md](UI_TUNER_GUIDE.md) for controls and [UI_STRUCTURE.md](UI_STRUCTURE.md) for coordinates/draw functions.

![CYD UI tuner preview](docs/images/ui-tuner-preview.png)

**JSON is not firmware configuration.** Translate changes manually into `ClockWeatherCYD/ClockWeatherCYD.ino`, update tuner defaults and the JSON reference, then compile and separately upload. Native TFT_eSPI font glyphs/advances are bundled; geometry, icons, sample values and dynamic positioning are previews, not proof of pixel-perfect hardware output. The sample `device.local` address is illustrative; firmware does not provide mDNS.

## Security and licensing

- Setup uses HTTP Basic Auth over **unencrypted HTTP**, including on the LAN. Do not expose it to the internet or port-forward it. Use only a trusted network; no CSRF protection or rate limiting is implemented, and form values are not HTML-escaped.
- Wi-Fi/browser secrets are persisted in Preferences/NVS; this project does not enable encrypted storage, secure boot, or flash encryption. Anyone with device access may obtain them. The setup password is visible on-screen.
- MQTT is plaintext and unauthenticated. No credentials, private broker endpoints, or local Wi-Fi configuration are supplied in this release.
- Outbound HTTPS depends on the ESP32 HTTPClient implementation; this project does not configure certificate pinning or an explicit CA trust store. Do not assume transport authenticity has been validated.
- Third-party TFT_eSPI font license notices are retained in `TFT_ESPI_LICENSE.txt` and the font asset. No license has been selected for the project's own code; do not assume an open-source license grant.

Hardware operation, provisioning and network behavior must be tested on your board; a successful compile is not hardware verification.

## LVGL edition

A separate native-LVGL firmware variant is available in [ClockWeatherCYD-LVGL](ClockWeatherCYD-LVGL/README.md). It is maintained alongside the original TFT_eSPI firmware above.
