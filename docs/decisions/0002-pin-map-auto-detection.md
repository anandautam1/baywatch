# 0002: Detect the M5Cam pin map at boot

- **Status:** accepted
- **Date:** 2026-12-10

## Context
M5Stack's ESP32 camera boards share a name but not a pinout: SCCB SDA is on
25 or 22, VSYNC on 22 or 25, and D0 on 17 (no PSRAM) or 32 (PSRAM boards use
GPIO 16/17). The exact revision of a board in hand is hard to tell.

## Decision
`components/m5cam_board` holds four pin maps as plain data. `camera_start()`
tries them in order (no-PSRAM maps first when there is no PSRAM; GPIO 17 maps
skipped when there is) and accepts a map only when it returns a frame that
starts with the JPEG marker `FF D8`. A wrong SDA fails at the sensor probe;
a wrong D0 corrupts the data so no JPEG marker is found.

## Alternatives considered
- A menuconfig choice of board: easy to get wrong, and a wrong choice gives
  confusing failures.
- Probing only the sensor: a wrong D0 still finds the sensor.

## Consequences
The same firmware runs on all four known revisions. Host tests check the
maps (no reused pins, no outputs on input-only pins, PSRAM maps avoid 16/17).

## Evidence
On the development board the first map, "M5Cam (no PSRAM, SDA 25)", was
accepted at boot: OV2640 PID 0x26 detected, valid JPEG frames.
