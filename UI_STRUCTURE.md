# ClockWeatherCYD UI Structure and Sizing Guide

This document describes the current firmware UI and points to the values to change when adjusting layout, text size, spacing, or touch areas.

Source of truth: `ClockWeatherCYD/ClockWeatherCYD.ino`. Coordinates below are current pixel coordinates, not a separate design specification. Display rotation is `1`, so the logical screen is **320 × 240 px**, landscape. Coordinates start at the top-left: `x=0..319`, `y=0..239`.

## Quick adjustment map

| What to change | Function / constants |
|---|---|
| Top navigation position, size, labels | `drawTabs()` |
| Navigation touch boundaries | `handleTouch()` (`y < 48`, x thresholds 80/159/238) |
| Clock page layout and clock font | `drawClock()` |
| Clock right-side data and hourly strip | `drawWeather()` |
| Full forecast page | `drawFullWeather()` |
| Stopwatch title/time/buttons | `showPage()`, `drawStopwatchTime()`, `drawStopwatchControls()` |
| Settings labels and brightness slider | `drawSettingsPage()`, `drawBrightnessControl()` |
| Colors | `BG`, `PANEL`, `WHITE`, `MUTED`, `CYAN`, `ORANGE`, `GREEN`, `AQI_HAZARD_COLOR` constants |
| Touch alignment / calibration | `TOUCH_X_MIN/MAX`, `TOUCH_Y_MIN/MAX`, `readTouch()` |
| Browser setup page typography and spacing | CSS string in `pageHtml()` |
| Available TFT fonts | Arduino CLI/TFT_eSPI build flags and `README.md` |

Most positions are literal arguments to `drawString`, `fillRect`, `fillRoundRect`, and related TFT_eSPI calls. Change those values in the relevant function; there is no shared layout/theme system currently.

## TFT typography and spacing conventions

- The display uses TFT_eSPI with `tft.setTextDatum(TL_DATUM)` (top-left datum) at initialization. `drawCentreString` and `drawRightString` set alignment for those individual calls.
- TFT font IDs in this firmware: `1` is the small built-in/GLCD font, `2` is a compact larger font, `4` a medium font, `6` a large font, and `7` the large seven-segment clock font. Font 7 is enabled by the build flags in `README.md` and is approximately 48 px high. The actual width depends on the string; use `tft.textWidth(text, fontId)` for fit checks.
- The clock chooses font 7 or 6 dynamically to fit the time region. The stopwatch chooses font 6 or 4 based on its measured width. Do not hard-code a smaller width assumption without checking the longest displayed value.
- `fitText(value, maxWidth, font)` truncates with `...`; it is used on variable-length city, details, and address strings.
- Typical small-label font is ID 1. Use it for dense metadata, not primary values. IDs 2 and 4 are used for values/titles; IDs 6/7 are for oversized counters.
- Coordinates passed to `drawString` are the top-left anchor under the current datum. `drawCentreString` uses the x argument as the center anchor; `drawRightString` uses it as the right edge.
- Common layout gaps: 8–12 px outer margins; 10–14 px between label/value rows; 6–8 px rounded-card corners; 13 px vertical spacing for compact forecast high/low labels.

## Shared navigation

`drawTabs()` draws four equally sized touch tabs across the top:

| Tab | x | y | width × height | Centered label | Active style |
|---|---:|---:|---:|---|---|
| CLOCK | 3 | 4 | 76 × 30 | font 1, center at x+38, y=15 | CYAN fill, BG text |
| WEATHER | 82 | 4 | 76 × 30 | font 1 | CYAN fill, BG text |
| TIMER | 161 | 4 | 76 × 30 | font 1 | CYAN fill, BG text |
| SETTINGS | 240 | 4 | 76 × 30 | font 1 | CYAN fill, BG text |

Inactive tabs use `PANEL` fill and `WHITE` text. Horizontal gaps are 3 px between tabs. The tab bar uses the top 34 px; touch accepts the broader band `y < 48` and selects by x: `<80`, `<159`, `<238`, otherwise Settings. If changing tab geometry, update both drawing and hit-test boundaries together.

## CLOCK page

The page body starts below the tabs. The overall background is `BG`.

### Left: local clock

Clock region is cleared by `fillRect(8,44,224,120)` and ends before the vertical divider at x=232 (y=45..135). The available text width is calculated from `CLOCK_X=11` to the divider with a 5 px margin.

| Element | Position / bounds | Font | Notes |
|---|---|---:|---|
| LOCAL TIME | x=128, y=150 | 1 | CYAN section label |
| Main `HH:MM` | centered within available clock width, y=63 (sample x=30) | 7, fallback 6 | WHITE; largest font selected if it fits with seconds |
| Seconds `:SS` | x = centered clock start + measured main-time width + 2; y=90 | 4 | WHITE; remains smaller than HH:MM |
| Date | x=12, y=140 | 2 | RGB565 `0xFCAC`, format `Day, DD Mon` |
| Divider | x=232, y=45, height 91 | — | PANEL vertical line; 5 px text margin |

The clock clears and redraws only changed time/date fields to reduce flicker. The initial clock redraw region is `(8,44)`, `224×120`. Main time and seconds are centered as one measured-width group; each field has its own erase region. The date clears to its measured Font2 width from `(11,138)` before drawing at `(12,140)`.

### Right: room and outside weather

The right-rail text area begins at x=245 and is cleared by `drawWeather()` over 65×132 px. The clock divider at x=232 and separator at y=100 remain outside the clear area.

| Element | Position | Font | Notes |
|---|---:|---:|---|
| ROOM | x=255, y=50 | 1 | CYAN |
| Room temperature | x=255, y=60 | 2 | WHITE |
| Room humidity | x=255, y=80 | 2 | WHITE |
| Horizontal separator | x=233, y=100, width 76 | — | PANEL; begins just to the right of the divider |
| WEATHER | x=255, y=105 | 1 | CYAN |
| Outside temperature | x=255, y=115 | 2 | WHITE |
| Outside humidity | x=255, y=135 | 2 | WHITE |
| AQI | x=255, y=155 | 2 | Normal/bad/hazard color by US AQI value |

### Bottom: three-hour strip

A horizontal separator spans x=8..311 at y=153. `NEXT 3 HOURS` is at `(12,180)`, font 1, CYAN. The separator is below the outside-humidity glyph and above AQI.

The rounded card is `(7,194)` size `304×40`, radius 6, PANEL. It contains three roughly 101 px columns. Column origins are x=7, 108, and 209; separators for columns 2 and 3 run y=199..229. Each column displays:

- Forecast time at x=12/113/217, y=208, font 1, MUTED.
- Weather icon near `(columnX+35,201)` (icon drawing uses about 27×26 px).
- Forecast temperature at `(columnX+64,208)`, font 2, WHITE.

## WEATHER page

### Current conditions card

- Place/city: x=12, y=47, font 2, CYAN; clipped to 200 px.
- Status: right edge x=307, y=49, font 1, MUTED.
- Main card: `(10,67)`, `300×65`, radius 8, PANEL.
- Weather icon: `(20,81)`.
- Current temperature: `(52,75)`, font 4, WHITE.
- Condition text: `(53,108)`, font 2, MUTED.
- Details column begins x=139: feels-like / RH at y=79, wind y=96, rain y=113; font 1. First line is clipped to 166 px.

### Four-day forecast cards

- Heading `4-DAY FORECAST`: `(12,140)`, font 1, CYAN.
- Four cards: card i starts at `x=10 + i*76`, y=155; size `70×77`, radius 6, PANEL.
- Date centered at card center x+35, y=161; font 1.
- Weather icon at `(x+23,177)`.
- High centered at `(x+35,205)`, font 1, ORANGE.
- Low centered at `(x+35,218)`, font 1, CYAN.

The cards have 6 px horizontal gaps. To increase the card width, recalculate all four positions to keep the last card within the 320 px screen.

## TIMER / stopwatch page

- Title `STOPWATCH`: centered x=160, y=52, font 2, CYAN.
- Timer digits: centered horizontally within screen at y=88; font 6 if measured text width is at most 300 px, otherwise font 4. The redraw region is `(8,86)` size `304×58`.
- Spinner center `(287,116)`, radius about 10 px; animated while running.
- START/PAUSE button: `(19,166)`, `136×52`, radius 8. Green when stopped, orange while running. Centered label at `(87,182)`, font 2.
- RESET button: `(165,166)`, `136×52`, radius 8. PANEL fill; centered label at `(233,182)`, font 2.
- Touch handling for timer buttons is y=160..224; x<160 operates start/pause, x>=160 resets.

The stopwatch updates while running even if another page is displayed. Elapsed time is retained across page changes but resets on reboot.

## SETTINGS page

| Content | Position | Font / style |
|---|---:|---|
| DEVICE SETTINGS | x=12, y=50 | 2, CYAN |
| Place label/value | y=83; labels x=12, value right edge x=307 | 2; MUTED label, WHITE value |
| UTC offset label/value | y=111 | 2 |
| Wi-Fi status label/value | y=139 | 2; status GREEN when connected, ORANGE otherwise |
| DISPLAY BRIGHTNESS heading | x=12, y=157 | 1, CYAN |
| Brightness track | `(14,169)`, width 292, height 20, radius 8 | PANEL track, CYAN fill, WHITE thumb |
| DIM / percentage | y=186 | 1, MUTED |
| Browser instruction | x=12, y=204 | 1, CYAN |
| Browser address | x=12, y=217 | 1, WHITE; clipped to 300 px |
| Browser credentials | x=12, y=230 | 1, MUTED |

Brightness touch input is accepted for x=14..306 and y=165..195. It maps to PWM values 20..255 and saves immediately. The display text maps that same range to 8..100%.

## Browser setup page

The setup page is generated by `pageHtml()` as inline HTML/CSS (not the TFT layout). Current CSS values:

| CSS selector | Current styling |
|---|---|
| `body` | `font:16px system-ui`; background `#101827`; text `#eef`; padding `20px`; max width `480px`; centered with `margin:auto` |
| `input` | `box-sizing:border-box`; width `100%`; padding `12px`; margin `5px 0 14px`; radius `8px`; no border |
| `button` | padding `13px`; background `#22b8cf`; no border; radius `8px`; width `100%`; bold |
| `small` | color `#abc` |

The form has a heading, then Wi-Fi SSID/password, city/place, latitude, longitude and UTC offset inputs, an explanatory note, and a full-width Save settings button. Change body typography/overall width in the CSS within `pageHtml()`; change vertical form density by adjusting input padding and margins. The form is served at `/` and `/settings` and uses browser Basic Auth.

## Colors and units

Display colors are RGB565 constants near the top of `ClockWeatherCYD/ClockWeatherCYD.ino`:

| Constant | Current RGB565 value | Use |
|---|---:|---|
| `BG` | `0x0861` | Screen background |
| `PANEL` | `0x10A2` | Cards, inactive tabs, separators |
| `WHITE` | `0xFFFF` | Main text and highlights |
| `MUTED` | `0x9CF3` | Secondary text |
| `CYAN` | `0x4DFF` | Accent/active navigation |
| `ORANGE` | `0xFD20` | High temperature / running timer |
| `GREEN` | `0x5EAC` | Stopped timer / connected status |
| `AQI_HAZARD_COLOR` | `0xF800` | Hazard AQI text |

US AQI text colors are: Normal 0–50 (`GREEN`), Bad 51–150 (`ORANGE`), Hazard 151+ (`AQI_HAZARD_COLOR`); missing/invalid AQI uses `MUTED`.

All TFT geometry is in pixels. Font arguments are TFT_eSPI font IDs, not point sizes. Browser CSS dimensions are CSS pixels.

## Safe edit checklist

1. Edit coordinates in the draw function for the page you are changing.
2. Keep all rectangles inside x=0..319 and y=0..239; account for text height, not just its anchor coordinate.
3. For centered/right-aligned text, remember the anchor is the center/right edge, not the left edge.
4. When changing tab positions, also update `handleTouch()` x/y boundaries.
5. When changing brightness slider geometry, also update the touch range and value mapping in `handleTouch()`.
6. For large/dynamic text, use `tft.textWidth()` or `fitText()` and leave a little margin to avoid clipping.
7. Keep font build flags in sync with fonts used in code; current enabled-font details are in `README.md`.
