# ClockWeatherCYD — LVGL 9.6.0 edition

Separate project derived from the sanitized v0.2 source; original firmware is not edited. All four tabs are native LVGL widgets: Clock, Weather, Timer, Settings. Layout is redesigned, not a pixel-identical port of the TFT drawing/tuner. Weather uses compact native LVGL vector icons for current, hourly and daily conditions. Weather and Settings can scroll vertically to expose all information on the 320x240 screen.

## Build

The Bash build script requires Arduino CLI, ESP32 core 3.3.11, TFT_eSPI 2.5.43, PubSubClient 2.8 and LVGL 9.6.0.

From this project directory, run:

```sh
bash build.sh
```

On Windows, run the command from Git Bash. `build.sh` compiles `ClockWeatherCYD_LVGL/ClockWeatherCYD_LVGL.ino` for `esp32:esp32:jczn_2432s028r:PartitionScheme=huge_app`. Build outputs go in `build/`. This partition provides 3 MiB for the app and disables OTA on 4 MiB flash. Consider existing filesystem/data before flashing; back up anything important.

## Implementation

Clock, Weather, Timer and Settings use a compact 320×240 layout with scrollable Weather and Settings pages. The Clock page includes current conditions and hourly forecast; Weather shows a three-day forecast. Touch navigation supports tabs and horizontal swipes.

- ILI9341 TFT SPI: MOSI13, MISO12, SCLK14, CS15, DC2, reset -1, backlight21; HSPI, 40MHz, rotation1.
- Original XPT2046 driver/calibration retained: separate VSPI SCLK25/MISO39/MOSI32/CS33/IRQ36. Raw Y maps to screen X, original raw X mapping to screen Y. LVGL indev supplies continuous press/release for buttons, scrolling and slider.
- LVGL9 RGB565 partial rendering, one 320x12 buffer (7,680 bytes). Flush explicitly swaps RGB565 bytes once, then TFT `pushColors(..., false)` avoids a second swap. Synchronous transfer completes before flush-ready.
- 64 KiB LVGL builtin heap, Montserrat12/14/20/32/48 configured in `lv_conf.h`. No PSRAM dependency. Static RAM report does not include runtime TLS/network allocations or FreeRTOS task stacks; on-device heap testing remains necessary.
- Only Arduino loop and its callbacks access LVGL. Dedicated core0 network task owns WiFi/HTTP/MQTT/WebServer and mutable weather/String state; a length-one FreeRTOS POD queue carries bounded snapshots to GUI. Blocking weather requests cannot stall the GUI. They can delay MQTT/provisioning servicing inside that network task (up to request timeouts); this is not an asynchronous network stack.
- `millis()` LVGL tick callback, nonblocking getLocalTime timeout0 and approximately 5ms GUI handler cadence. Stopwatch uses unsigned millis deltas, start/pause/reset, resets on reboot. Very long stopwatch durations eventually wrap with 32-bit elapsed milliseconds, as original.
- Current temperature, RH, feels-like, precipitation, wind; next three hours; next-three-day high/low/condition; US AQI and PM2.5; independent room MQTT scalar readings retained. Refresh 15 minutes. Weather icons are drawn from native LVGL rectangles and lines; no bitmap assets are required.
- Brightness slider 20..255 applies live, persists only on release via a separate Preferences instance. Existing brightness is loaded and clamped before GUI creation.

## Provisioning and MQTT

On first boot a random persisted 16-character password protects both `CYD-Clock-Setup` AP and browser HTTP Basic Auth (username `admin`). See Settings tab for password and address. No saved WiFi: AP starts immediately; saved WiFi disconnected for one minute: recovery AP starts. AP stops after station connects. Visit `/settings`, set 2.4GHz WiFi, location coordinates and fixed UTC offset. Saving reboots. A blank WiFi password keeps the existing one. NTP starts after initial weather requests. DST is not automatic.

Optional MQTT: copy `ClockWeatherCYD_LVGL/config.example.h` to ignored `config.local.h`, then set the broker and temperature/humidity scalar topics. Defaults are empty, so MQTT is disabled until configured. Do not commit secrets. MQTT uses unauthenticated plaintext on port 1883.

Security limitations inherited from sanitized base: HTTP Basic is unencrypted, no CSRF/rate limiting, form values not HTML escaped, NVS not encrypted, setup password visible on display; use trusted networks only, never port-forward. Outbound HTTPS has no explicit project CA trust configuration; authenticity has not been validated. MQTT is not TLS authenticated.

## Verification and limitations

Build verification passed with Arduino CLI. Hardware rendering and touch alignment, WiFi recovery, MQTT delivery, TLS memory headroom and long-run GUI responsiveness still need testing on the device. The original TFT layout tuner does not configure this LVGL project. No license grant is made for the original project code; third-party libraries retain their own licenses.