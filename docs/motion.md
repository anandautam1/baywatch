# Motion detection

Code: `components/motion` (plain C, no ESP-IDF dependency, unit-tested on the
host) and `main/watch.c` (the task that feeds it).

## Pipeline

```
JPEG frame ─▶ jpg2rgb565_bounded(1/8 scale) ─▶ box-average k×k ─▶ luma ─▶ motion_update()
  640×480        80×60 RGB565 (little-endian)     k from motion_box_factor()
```

`motion_box_factor()` picks the smallest box size `k` so the thumbnail fits
`MOTION_MAX_PIXELS` (80 × 60 = 4800): VGA uses k = 1 (80×60), SVGA k = 2
(50×37), UXGA k = 3 (66×50).

## Detector (`motion_update`)

For each frame, against a per-pixel background:

1. **Light compensation.** Compute the *median* of `frame - background` with a
   511-bin histogram and subtract it from every pixel. Auto exposure or a
   garage light shifts the whole frame; the median removes that, and unlike
   the mean it is not dragged by a car covering less than half the frame.
2. **Count changed pixels** whose compensated difference exceeds
   `pixel_threshold` (default 25).
3. **Area threshold.** Motion when changed pixels ≥ `area_permille`
   (default 30 = 3 %) on `confirm_frames` (2) consecutive frames. A single
   frame over the area sets `over_threshold`; the firmware blinks the LED on
   that at once, while the event still waits for confirmation
   ({doc}`decisions/0016-led-fast-trigger`).
4. **Background update.** Exponential moving average with rate
   1/2^`learn_shift` (default 1/8), always at least one step, so a parked car
   becomes background.
5. **Warm-up.** The first frame plus `warmup_frames` (6 s worth) only copy into
   the background: the OV2640 needs about 5 s to settle its exposure.

`new_event` is the rising edge (still → motion); the event log keeps the last
8 events with their uptime and changed area.

## Lessons from hardware ({doc}`decisions/0004-motion-detector-design`)

- **Byte order.** esp32-camera 2.2 decodes through `esp_jpeg` with
  `swap_color_bytes = 0`, so RGB565 comes out **little-endian**. Reading it
  big-endian made green-channel noise look like large brightness changes: a
  still scene showed ~10 levels of average difference between consecutive
  frames, against 0.9 when read correctly. That caused one alarm that never
  ended. A regression test (`Rgb565.GreenLsbNoiseIsSmall`) guards it.
- **Settling time.** With a 3 s warm-up a false alarm fired at 5 s; this
  turned out to be the byte-order bug, but the 6 s warm-up stays as margin.

## Tests

`tests/host/test_motion.cpp`: still scenes, a moving square, area threshold,
background learning, global brightness shift, warm-up, confirmation,
large-object median behaviour, RGB565 conversion, box averaging.
