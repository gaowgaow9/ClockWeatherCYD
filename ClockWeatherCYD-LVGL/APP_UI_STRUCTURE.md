# ClockWeatherCYD-LVGL: UI and application structure

Updated: 6 December 2026. This describes the current firmware source and latest flashed build, rather than earlier design previews.

## Overview

A landscape clock, weather display and stopwatch for the ESP32-2432S028R (CYD). The 320 x 240 ILI9341 touchscreen uses LVGL 9.6.0, TFT_eSPI and the original XPT2046 touch calibration. Four native LVGL tabs share a near-black theme.

| Item | Current configuration |
| --- | --- |
| Screens | Clock, Weather, Timer, Settings |
| Navigation | Tap a tab or swipe left/right |
| Tab bar | 28 px high |
| Page area | 212 px high, with 6 px padding |
| Usable content | 308 x 200 px |
| Latest target | ESP32 on COM18 |
| Build profile | esp32:esp32:jczn_2432s028r:PartitionScheme=huge_app |
| Storage | 4 MiB flash; 3 MiB application partition; no OTA |

## Theme and typography

| Role | Color / font |
| --- | --- |
| Background | #020303, near-black |
| Cards | #101313, charcoal |
| Primary text | #F2F5F4 |
| Secondary text | #A5B0AE |
| Accent | #70DFC3, mint |
| Selected tab | #1B2925 background with mint bottom border |
| Card shape | 8 px corner radius, normally 6 px padding |
| Fonts | Montserrat 12, 14, 20, 32 and 48 |

Clock and stopwatch use cyd_digits_64, a condensed numeric bitmap font with 64px-tall digits, fixed 32px digit advances and 10px colons. It contains only -, 0-9 and : and uses 7840 bitmap bytes. Seconds retain fixed-width 20px Montserrat digits. Label boxes have fixed sizes, do not wrap, and update only when displayed values change. The font generator and attribution are included in the project.

## Clock screen

The upper section has a roughly 2:1 width split: a 202 px clock card, a 4 px gap, and a 102 px readings card. The lower section holds three hourly forecast columns.

```text
+--------------------------------------+
| Clock | Weather | Timer | Settings    |
+------------------------+-------------+
| LOCAL TIME             | T     29.9 C|
|                        | RH      51% |
|   HH:MM:ss              | out T 22.9 C|
|                        | out RH  80% |
| Sun, 06 Dec 2026        | AQI      63 |
+------------------------+-------------+
| NEXT HOURS                           |
+------------+------------+------------+
|   21:00    |   22:00    |   23:00    |
| icon  23°  | icon  22°  | icon  22°  |
+------------+------------+------------+
```

Values above are illustrative; the device displays live data.

| Element | Layout and behavior |
| --- | --- |
| Time | HH:MM with 64 px tall condensed digits; :ss at 20 px; fixed positions and shared baseline |
| Date | 12 px text below the time |
| T | MQTT room temperature; 20 px number and separate 12 px degree-C unit |
| RH | MQTT room humidity; 14 px value with % |
| out T | Outdoor temperature from Open-Meteo; same styling as room T |
| out RH | Outdoor humidity from Open-Meteo; 14 px value with % |
| AQI | US AQI, with three-level text color |
| Next hours | Three 100 x 53 px cards; time, vector weather icon and temperature |

The top cards are 128 px high. The hourly heading starts at y=133, and hourly cards at y=147. Coordinates are relative to the page content origin. The final cards end at y=200. Very wide temperature values omit the decimal instead of shrinking the temperature font.

## Weather screen

```text
+--------------------------------------+
| Clock | Weather | Timer | Settings    |
+------------------------+-------------+
| Location               | FEELS LIKE  |
| 22.9°C       icon      | 24.1°C      |
| Condition              | HUMIDITY    |
|                        | 80%         |
+------------------------+-------------+
| WIND    | RAIN    | US AQI | PM2.5    |
| 8 km/h  | 0.0 mm  | 63     | 13.8     |
+--------------------------------------+
| NEXT THREE DAYS                      |
+------------+------------+------------+
|   12-07    |   12-08    |   12-09    |
| icon H 29° | icon H 30° | icon H 29° |
|      L 22° |      L 22° |      L 21° |
+------------+------------+------------+
```

The PM2.5 value on the actual screen includes ug/m3. Diagram values are illustrative.

| Region | Position and content |
| --- | --- |
| Upper left | x=0, y=0, 202 x 90 px; location, 32 px current temperature, condition and icon |
| Upper right | x=206, y=0, 102 x 90 px; feels-like temperature and humidity, with 20 px values |
| Middle row | x=0, y=94, 308 x 40 px; four columns for wind, rain, US AQI and PM2.5 |
| Forecast heading | y=136; NEXT THREE DAYS |
| Daily forecasts | y=152; three 100 x 48 px cards with date, icon, high and low |

Location and condition labels use ellipses for long text. Daily forecasts use API indices 1, 2 and 3: tomorrow and the next two days, excluding today.

### Air-quality text colors

These are three simplified display bands, not the complete six-category US AQI scale. AQI and PM2.5 are colored independently. PM2.5 uses the current concentration rather than deriving its color from overall AQI.

| Text color | US AQI | PM2.5 concentration |
| --- | --- | --- |
| Green #75E09A | 0-50 | 0-9.0 ug/m3 |
| Amber #FFCD66 | 51-100 | Above 9.0 through 35.4 ug/m3 |
| Red #FF7878 | Above 100 | Above 35.4 ug/m3 |
| Gray | Missing or invalid | Missing or invalid |

Breakpoint reference: [US EPA AQI breakpoints](https://aqs.epa.gov/aqsweb/documents/codetables/aqi_breakpoints.html). The same AQI coloring is applied on the Clock screen.

### Weather icons

Icons are native LVGL drawing callbacks using rounded rectangles and lines, without image downloads or a separate icon font. Conditions include sun, partly cloudy, cloud, fog, rain, snow and storm; unavailable data shows a dash. Seven icon widgets are used: three hourly, one current and three daily. Icon codes cross the snapshot queue; rendering stays in the UI task.

## Timer screen

| Element | Current layout |
| --- | --- |
| Heading | Compact STOPWATCH label |
| Timer card | x=0, y=22, 308 x 114 px |
| Time | HH:MM:SS, 64 px tall condensed fixed-width digits, normal spacing, centered in a fixed 296 x 70 px label |
| Controls | START / PAUSE and RESET, each 152 x 48 px, at y=148 |

Start begins elapsed time. Pause preserves accumulated time. Reset stops and clears it. Values are based on unsigned millis() differences; the stopwatch resets after reboot and eventually wraps after a full 32-bit elapsed-millisecond cycle. Hours can grow beyond two digits. A paused, unchanged value does not trigger another label-text update.

## Settings screen

Brightness appears first, followed by connection and provisioning details. The brightness range is 20-255; movement updates the backlight immediately and release saves the value. Long setup details remain accessible through vertical scrolling.

The screen shows the configured place and UTC offset, Wi-Fi state, settings address, setup AP name and browser login information. Actual passwords and MQTT endpoint/topic values are deliberately excluded from this document.

- Browser settings path: /settings; browser username: admin.
- Setup AP name: CYD-Clock-Setup.
- With no saved Wi-Fi, the setup AP starts immediately. A saved connection failing for one minute triggers recovery AP mode.
- The AP stops after station connection succeeds.
- Saving browser settings stores Wi-Fi/location/UTC configuration and reboots. A blank Wi-Fi password keeps the stored password.
- The UTC offset is fixed; daylight-saving changes are not automatic.

## Runtime architecture

```text
Open-Meteo weather / air quality     MQTT room sensor
                  |                       |
                  +----------+------------+
                             v
             networkTask on core 0
       Wi-Fi + HTTP + MQTT + setup WebServer
                             |
             Snapshot POD / length-one queue
                  xQueueOverwrite()
                             |
                  xQueueReceive()
                             v
                  Arduino loop / LVGL
       widget updates + LVGL timer handler
                  |                 ^
           RGB565 flush          touch input
                  v                 |
             TFT_eSPI          XPT2046 SPI
                  v
          ILI9341 320 x 240 LCD
```

| Component | Responsibility |
| --- | --- |
| setup() | Hardware initialization, load preferences, MQTT/server setup, initGui(), start network task |
| networkTask() | Own network objects and mutable weather state; run MQTT, provisioning and scheduled requests |
| publishSnapshot() | Format bounded display strings and copy icon codes / AQI / PM2.5 into a POD snapshot |
| Snapshot queue | One latest snapshot; overwriting discards older queued state |
| loop() | Consume snapshots, update widgets and clock/stopwatch, call lv_timer_handler() |
| initGui() | Create the tab view, cards, labels, controls, icons and fixed-width font descriptors |
| weatherIconDraw() | Draw weather symbols inside LVGL draw events |
| flushDisplay() | Swap RGB565 bytes once, transfer pixels synchronously, signal flush completion |
| touchRead() | Forward original calibrated touch coordinates and press/release state to LVGL |

Only loop() and its callbacks access widgets. Weather/AQI requests can block the network task, including MQTT/provisioning servicing, but do not run inside the LVGL loop. The network task delays 50 ms per iteration; the UI handler loop delays about 5 ms. Clock/stopwatch display calculations run every 100 ms, with unchanged numeric text skipped.

## Data sources and persistence

| Data | Source / cadence |
| --- | --- |
| Time | NTP; configured after the initial weather requests |
| Current and hourly weather | Open-Meteo forecast API |
| Daily forecasts | Four days fetched, with only the next three displayed |
| Air quality | Open-Meteo air-quality API; US AQI and PM2.5 |
| Weather/AQI refresh | First Wi-Fi connection and approximately every 15 minutes |
| Room T and RH | Two independent scalar MQTT topics; broker configuration copied from original CYD firmware into ignored config.local.h |
| MQTT retry | 10 seconds; TCP port 1883 |
| Stored configuration | ESP32 Preferences / NVS namespace clockwx |
| Brightness | Loaded on startup; persisted on slider release |
| Stopwatch | RAM only; not restored after reboot |

## Hardware and rendering

| Part | Configuration |
| --- | --- |
| MCU | ESP32; no PSRAM dependency |
| Display | ILI9341, 320 x 240 landscape, rotation 1 |
| Display SPI | HSPI, 40 MHz; MOSI 13, MISO 12, SCLK 14, CS 15, DC 2, reset -1 |
| Backlight | GPIO 21, PWM |
| Touch SPI | VSPI; SCLK 25, MISO 39, MOSI 32, CS 33, IRQ 36 |
| Framebuffer | RGB565 partial rendering, 320 x 12 pixels = 7,680 bytes |
| LVGL memory | Built-in 64 KiB heap |

## Project file map

| File / directory | Purpose |
| --- | --- |
| ClockWeatherCYD_LVGL/ClockWeatherCYD_LVGL.ino | Application, services, UI, rendering and touch integration |
| ClockWeatherCYD_LVGL/lv_conf.h | Project-local LVGL settings and enabled fonts |
| ClockWeatherCYD_LVGL/mqtt_display.h | MQTT scalar payload parsing helpers |
| ClockWeatherCYD_LVGL/config.example.h | Empty public MQTT configuration template |
| ClockWeatherCYD_LVGL/config.local.h | Ignored local MQTT settings; do not publish |
| build.sh | Reproducible Arduino CLI build with display flags and quoted LV_CONF_PATH |
| build/ | Compiled application, bootloader, partitions and merged binary; ignored |
| compile.log | Latest successful build size report |
| test_project.py | Source/architecture regression checks; not hardware UI tests |
| original-before.json / original-after.json | SHA-256 manifests used to check the original CYD project |
| output/clock-layout-preview.html | Earlier approved Clock mockup; not a live view of the firmware |
| APP_UI_STRUCTURE.md / APP_UI_STRUCTURE.html | This current UI and structure summary |

## Latest validation and limits

Latest successful build: 1,522,047 bytes of application code (48% of the selected app partition), and 124,572 bytes of static global memory reported by Arduino (38%). Static totals exclude runtime network/TLS allocations and task stacks.

The firmware was flashed to COM18, flash hashes verified, and the device restarted. Serial output confirmed weather, air quality, NTP initialization, and live MQTT room readings. Fixed text widths were checked against the font metrics. Screen appearance, swipe/touch behavior, and long-run memory stability still require observation on the physical device; serial success is not a visual UI test.

Existing implementation limits: HTTP Basic setup and MQTT are unencrypted; NVS is not encrypted; the setup password is visible on the device; outbound HTTPS has no project CA trust configuration. The original CYD firmware project was kept separate from this LVGL implementation.
