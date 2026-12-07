#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
ROOT="$(pwd -W 2>/dev/null || pwd)"
LVFLAGS="-DLV_CONF_PATH=\"$ROOT/ClockWeatherCYD_LVGL/lv_conf.h\""
arduino-cli compile --fqbn esp32:esp32:jczn_2432s028r:PartitionScheme=huge_app --build-path "$ROOT/build" \
 --build-property "compiler.c.extra_flags=$LVFLAGS" \
 --build-property "compiler.cpp.extra_flags=-DUSER_SETUP_LOADED -DILI9341_DRIVER -DLOAD_GLCD -DLOAD_FONT2 -DLOAD_FONT4 -DLOAD_FONT6 -DLOAD_FONT7 -DTFT_WIDTH=240 -DTFT_HEIGHT=320 -DTFT_MISO=12 -DTFT_MOSI=13 -DTFT_SCLK=14 -DTFT_CS=15 -DTFT_DC=2 -DTFT_RST=-1 -DTFT_BL=21 -DSPI_FREQUENCY=40000000 -DUSE_HSPI_PORT $LVFLAGS" "$ROOT/ClockWeatherCYD_LVGL" "$@"
