# Hardware

## Board under test

Facts measured on the development board (2026-12-10) unless marked otherwise.

| Item | Value | Source |
|---|---|---|
| Chip | ESP32-D0WDQ6 rev 1.0, dual core, 240 MHz | `esptool flash-id` |
| Flash | 4 MB (manufacturer 0xC8) | `esptool flash-id` |
| PSRAM | none | boot log: `PSRAM ID read error` when enabled |
| Camera | OV2640, PID 0x26, SCCB address 0x30 | boot log |
| Pin map that works | "M5Cam (no PSRAM, SDA 25)" | boot log |
| Serial | USB-UART, `/dev/cu.usbserial-*` on macOS, 115200 baud | |

## Camera pin maps

M5Cam revisions differ in three pins. The firmware tries each map in order
and keeps the first that delivers a valid JPEG
({doc}`decisions/0002-pin-map-auto-detection`).

| Map | SCCB SDA | VSYNC | D0 | Needs no PSRAM |
|---|---|---|---|---|
| M5Cam (no PSRAM, SDA 25) | 25 | 22 | 17 | yes |
| M5Cam (no PSRAM, SDA 22) | 22 | 25 | 17 | yes |
| M5Camera A (PSRAM, SDA 25) | 25 | 22 | 32 | no |
| M5Camera B (PSRAM, SDA 22) | 22 | 25 | 32 | no |

Common to all: RESET 15, XCLK 27, SCL 23, D1-D7 = 35, 34, 5, 39, 18, 36, 19,
HREF 26, PCLK 21, no PWDN. Source: `components/m5cam_board/m5cam_board.c`
(from the M5Stack docs and esp32-camera's `camera_pins.h`). Host tests check
that no map reuses a pin, outputs avoid input-only GPIO 34-39, and PSRAM maps
avoid GPIO 16/17.

## Free GPIOs

Not used by any camera map: 4, 12, 13, 14 (and 2, 0 with boot caveats).

| GPIO | Use | Notes |
|---|---|---|
| 14 | status LED | M5Stack docs list the M5Camera LED on IO14; may not be fitted on every board ({doc}`decisions/0012-status-led`) |
| 13 | Grove port (SCL) | candidate for a relay; M5Stack docs list IO13 on M5Camera A and B |
| 4 / 12 | Grove port (SDA) | IO12 on model A, IO4 on model B; **IO12 is a boot strapping pin**, avoid for outputs |

## Lens

The OV2640 module has a **fixed-focus** lens: no autofocus is possible.
Focus by turning the lens by hand (it may be glued). Snapshots taken during
development were strongly defocused until the lens was adjusted.
