# Device memory check

Measured on COM18 after flashing the diagnostic build, 6 December 2026.

| Item | Result |
| --- | --- |
| Physical flash | 4,194,304 bytes (4 MiB) |
| Compiled application | 1,522,047 bytes / 3,145,728-byte app partition (48%) |
| Flashed application image | 1,522,192 bytes, including image overhead |
| Static globals | 124,572 bytes (38% of Arduino's 327,680-byte static RAM budget) |
| Runtime internal heap total | 244,012 bytes |
| Runtime heap used after initial requests | 120,420 bytes (117.6 KiB) |
| Runtime heap free after initial requests | 123,592 bytes (120.7 KiB) |
| Minimum free heap since boot | 63,096 bytes (61.6 KiB) |
| Largest available contiguous heap block | 36,852 bytes (36.0 KiB) |
| LVGL configured memory pool | 65,536 bytes (64 KiB) |
| LVGL monitored usable pool | 61,228 bytes |
| LVGL used | 29,360 bytes (48%) |
| LVGL free | 31,868 bytes (31.1 KiB) |
| LVGL largest free block | 30,812 bytes |
| LVGL reported fragmentation | 4% |

The first sample during startup reported 117,136 bytes of free internal heap; the second sample after the initial weather/air-quality requests reported 123,592 bytes. Minimum free heap includes transient startup/network allocations. Static, internal-heap and LVGL-pool figures describe different accounting scopes and should not be added together.

Flash hashes verified. The device booted and fetched weather and air-quality data. No crash appeared in the captured startup logs. The capture ended after the second memory sample (about 35 seconds after boot) because COM18 became inaccessible. This is a short startup observation, not a long-run leak or full interaction test.

Serial memory diagnostics run after 5 seconds, then every 30 seconds. Raw relevant output is saved in memory-check.log. The ota_slot field is the Arduino API's next-update-partition size; it is not unused flash or a claim that this firmware supports OTA.
