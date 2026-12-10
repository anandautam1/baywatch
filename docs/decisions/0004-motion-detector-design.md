# 0004: Motion detector on 1/8-scale thumbnails

- **Status:** accepted
- **Date:** 2026-12-10

## Context
The ESP32 has no room for full-frame image processing next to Wi-Fi and the
camera. A garage scene changes without anything happening: lights switch on,
auto exposure drifts, a parked car should stop counting.

## Decision
See {doc}`../motion` for the full algorithm:
- Decode JPEG at 1/8 scale with esp32-camera's `jpg2rgb565_bounded`, box-
  average to at most 80×60, convert to luma.
- Per-pixel exponential-moving-average background.
- Subtract the **median** frame-to-background difference (light compensation).
- Motion = ≥ 3 % of pixels changed by > 25 levels on 2 consecutive frames,
  after a 6 s warm-up.
- The detector is plain C in its own component, so it is unit-tested on the
  host.

## Alternatives considered
- JPEG size changes as a motion signal: cheap but unreliable.
- Mean instead of median for light compensation: a large object drags the
  mean and makes the calm background look changed (found while writing tests).
- A longer warm-up alone: did not fix the false alarms (see Evidence).

## Consequences
About 20 KB of RAM, 4 checks per second; no full-frame analysis.

## Evidence
- First on-device runs raised one alarm right after warm-up that never ended.
  Per-frame logging showed ~20 % of pixels "changed" in a still scene. Raw
  thumbnails dumped over serial and decoded on the Mac showed the cause: the
  RGB565 output is **little-endian** (`esp_jpeg`, `swap_color_bytes = 0`).
  Consecutive still frames differ by 0.9 levels on average read correctly,
  and 10.6 levels (about 100 pixels over the threshold) read big-endian.
- After the fix: 0 false alarms in 240 frames on a still scene, repeated
  on several boots.
