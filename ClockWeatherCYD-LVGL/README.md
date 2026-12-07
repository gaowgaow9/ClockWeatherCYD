# ClockWeatherCYD — LVGL 9.6.0 edition

Separate project derived from the sanitized v0.2 source; original firmware is not edited. All four tabs are native LVGL widgets: Clock, Weather, Timer, Settings. Layout is redesigned, not a pixel-identical port of the TFT drawing/tuner. Weather uses compact native LVGL vector icons for current, hourly and daily conditions. Weather and Settings can scroll vertically to expose all information on the 320x240 screen.

## Build (no upload)

Already installed dependencies: Arduino CLI 1.5.1, ESP32 core 3.3.11, TFT_eSPI 2.5.43, PubSubClient 2.8, **lvgl 9.6.0**. No global library configuration is edited.

From Git Bash:

```sh
cd E:/aiapp/Arduino/ClockWeatherCYD-LVGL
bash build.sh
python test_project.py
```

`build.sh` is the complete reproducible command: it retains all original README TFT driver/pin/font flags and adds an **absolute, quoted LV_CONF_PATH to both compiler.c.extra_flags and compiler.cpp.extra_flags**. The matching sketch is `ClockWeatherCYD_LVGL/ClockWeatherCYD_LVGL.ino`. Build outputs are in `build/`; `compile.log` contains the verified build result.

FQBN: `esp32:esp32:jczn_2432s028r:PartitionScheme=huge_app`. Default 1.25 MiB app partition overflowed; Huge APP provides 3 MiB with no OTA on 4 MiB flash. This changes the partition layout; do not flash without considering any existing filesystem/data and backup requirements. NVS namespace `clockwx` is preserved; no erase/upload performed here.

## Implementation

UI polish: near-black background, charcoal cards and mint accents, 28px tab navigation with horizontal swipe navigation with selected-state highlighting, large HH:MM clock with baseline-aligned :ss and date in the left two-thirds; room temperature, room RH, outside temperature, outside RH and AQI in five single-line rows in the right third, with fixed 20px temperature numbers, smaller 14px RH/AQI values and 12px temperature units beside the numbers, rounded sensor and forecast cards, native LVGL symbols, and 48px stopwatch buttons with pressed feedback. Clock and hourly readings share one screen; three hourly forecast columns fit below the clock and room summary; Weather shows the next three days in three columns. Settings uses a compact brightness and connection layout. Explicit light label colors prevent the default theme from placing dark text on dark cards. Weather uses a 2:1 top split for current conditions versus feels-like/humidity, a four-column wind/rain/AQI/PM2.5 middle row and three compact daily cards. Long location/condition text uses ellipses; Settings retains vertical overflow scrolling for long credentials. Brightness is immediately accessible at the top of Settings. Icons use the existing font; no bitmap assets or extra framebuffer are required. Physical display and touch review is still required.

- ILI9341 TFT SPI: MOSI13, MISO12, SCLK14, CS15, DC2, reset -1, backlight21; HSPI, 40MHz, rotation1.
- Original XPT2046 driver/calibration retained: separate VSPI SCLK25/MISO39/MOSI32/CS33/IRQ36. Raw Y maps to screen X, original raw X mapping to screen Y. LVGL indev supplies continuous press/release for buttons, scrolling and slider.
- LVGL9 RGB565 partial rendering, one 320x12 buffer (7,680 bytes). Flush explicitly swaps RGB565 bytes once, then TFT `pushColors(..., false)` avoids a second swap. Synchronous transfer completes before flush-ready.
- 64 KiB LVGL builtin heap, Montserrat12/14/20/32/48 configured locally. No PSRAM dependency. Static RAM report does not include runtime TLS/network allocations or FreeRTOS task stacks; on-device heap testing remains necessary.
- Only Arduino loop and its callbacks access LVGL. Dedicated core0 network task owns WiFi/HTTP/MQTT/WebServer and mutable weather/String state; a length-one FreeRTOS POD queue carries bounded snapshots to GUI. Blocking weather requests cannot stall the GUI. They can delay MQTT/provisioning servicing inside that network task (up to request timeouts); this is not an asynchronous network stack.
- `millis()` LVGL tick callback, nonblocking getLocalTime timeout0 and approximately 5ms GUI handler cadence. Stopwatch uses unsigned millis deltas, start/pause/reset, resets on reboot. Very long stopwatch durations eventually wrap with 32-bit elapsed milliseconds, as original.
- Current temperature, RH, feels-like, precipitation, wind; next three hours; next-three-day high/low/condition; US AQI and PM2.5; independent room MQTT scalar readings retained. Refresh 15 minutes. Weather icons are drawn from native LVGL rectangles and lines; no bitmap assets are required.
- Brightness slider 20..255 applies live, persists only on release via a separate Preferences instance. Existing brightness is loaded and clamped before GUI creation.

## Provisioning and MQTT

On first boot a random persisted 16-character password protects both `CYD-Clock-Setup` AP and browser HTTP Basic Auth (username `admin`). See Settings tab for password and address. No saved WiFi: AP starts immediately; saved WiFi disconnected for one minute: recovery AP starts. AP stops after station connects. Visit `/settings`, set 2.4GHz WiFi, location coordinates and fixed UTC offset. Saving reboots. A blank WiFi password keeps the existing one. NTP starts after initial weather requests. DST is not automatic.

Optional MQTT: copy `ClockWeatherCYD_LVGL/config.example.h` to ignored `config.local.h`, set broker and temperature/humidity scalar topics. Defaults are empty/disabled. Do not commit secrets. The ignored local config was populated from the original CYD firmware at the user request to restore room sensor readings. Broker port1883, unauthenticated/plaintext as original.

Security limitations inherited from sanitized base: HTTP Basic is unencrypted, no CSRF/rate limiting, form values not HTML escaped, NVS not encrypted, setup password visible on display; use trusted networks only, never port-forward. Outbound HTTPS has no explicit project CA trust configuration; authenticity has not been validated. MQTT is not TLS authenticated.

## Verification and limitations

The source was checked locally for preservation of weather/AQI/touch/MQTT services, network/LVGL separation, protected provisioning, ignored local configuration, partial-buffer/RGB565 swap handling and four tabs. The firmware compiled successfully. These are source/build checks, not simulated hardware tests.

No flashing or serial access was performed. Hardware rendering/colors/touch alignment, WiFi recovery, MQTT delivery, TLS memory headroom and long-run GUI responsiveness still require tests on the physical CYD. The original TFT layout tuner does not configure this LVGL project. No license grant is implied for the original project code; third-party libraries retain their own licenses.







Air quality text uses three display bands: green for US AQI <=50 / PM2.5 <=9.0 ug/m3, amber for AQI 51..100 / PM2.5 >9.0..35.4, red above those ranges; unavailable values are gray. These collapse the EPA Good/Moderate/higher breakpoints into three UI colors; PM2.5 uses the current concentration independently of overall AQI. Reference: https://aqs.epa.gov/aqsweb/documents/codetables/aqi_breakpoints.html


Stopwatch uses 48px digits in a full-width 114px-high card; fixed-width digit cells use normal character spacing within the 296px text width. Start/Pause and Reset remain 48px high at the bottom.


Clock and stopwatch reuse Montserrat bitmaps with fixed digit advances (32px at size48, 14px at size20), disable kerning, use fixed single-line clipped boxes and only update text when its value changes. Clock HH:MM and :ss have fixed positions and a shared baseline; stopwatch has no adaptive tracking.


Numeric font trial: cyd_digits_64.c contains 64px-tall condensed digits with fixed 32px advances and 10px colons, generated from the local LVGL Montserrat TTF by tools/generate-digits64.ps1. Only -, 0-9 and : are included (7840 bitmap bytes, 4bpp). Clock and stopwatch now use it; seconds retain the fixed-width 20px font. License attribution is in cyd_digits_64.LICENSE.txt.
