# 0006: VGA by default, capped at VGA without PSRAM

- **Status:** accepted
- **Date:** 2026-12-10

## Context
QVGA (320×240) looked low quality. The OV2640 does up to 1600×1200, but
without PSRAM the JPEG frame buffer (width × height / 5) must fit in internal
RAM next to Wi-Fi.

## Decision
- Resolution and JPEG quality are menuconfig options; default **VGA**.
- Without PSRAM, a request above VGA runs at VGA (logged).
- If a buffer cannot be allocated (`ESP_FAIL` from `cam_config`), step down
  one size and retry.

## Alternatives considered
- SVGA without PSRAM: allocates, but leaves too little RAM (see Evidence).
- Keep QVGA: faster (~19 fps) but too coarse; still available as an option.

## Consequences
Sharper picture at ~6 fps. PSRAM boards can use any size.

## Evidence
See {doc}`../research/resolution`. Short version: VGA leaves ~72 KB free and
streams at ~6 fps; SVGA leaves ~24 KB and the stream stalls (`EV-EOF-OVF`).
An earlier SVGA failure that looked like "out of sockets" turned out to be
{doc}`0007-socket-budget`.
