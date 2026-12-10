# 0016: LED reacts to the first frame over the threshold, at top priority

- **Status:** accepted; checked by the owner with the LED finder build, pin not yet identified
- **Date:** 2026-12-10

## Context
The owner reported that the LED lagged behind movement. Measured on the
M5Cam (VGA, no PSRAM) with the old code:

- one motion check every ~455 ms: 250 ms pause + waiting for a fresh frame
  + ~50 ms decode and detector (frames were ~40 ms old when grabbed, so not
  stale);
- motion needs 2 frames in a row (`confirm_frames`), so ~0.9 s;
- the LED task polled every 150 ms at priority 2.

Worst case about 1.1 s from movement to the first blink.

## Decision
- The detector reports `over_threshold` for a single frame over
  `area_permille` (tested in `test_motion.cpp`). The motion task calls
  `led_motion()` on that frame, **before** recording or logging. The event
  (`MOVEMENT IN THE BAY!`, `/status`) still needs 2 frames, so the false-alarm
  filter stays for the log.
- `led_motion()` wakes the LED task with a task notification. The task
  sleeps until then and switches the LED on at once. Its priority is 6, above
  the web servers (5) and the motion task (4), so neither logging nor
  streaming delays it.
- The motion task logs each threshold crossing with the time from frame
  capture to LED trigger (`LED on: 4.3% changed, 92 ms after the frame was
  captured`). Every 40 frames it logs the frame age and check time.
- `BAYWATCH_MOTION_INTERVAL_MS` default 250 → 100. Warm-up is now sized from
  the real check period (pause + ~200 ms), so it stays ~6 s.

## Alternatives considered
- Keep the LED on confirmed motion only: one frame (~300-450 ms) later.
- Interval 50 ms or none: the motion task would take most frames from the
  single frame buffer and the stream would lose more fps.

## Consequences
A one-frame glitch blinks the LED for `BAYWATCH_LED_HOLD_MS` (2 s) without
an event in the log. The stream loses ~10 % fps.

## Evidence
2026-12-10, M5Cam, VGA, stream viewer on port 81:

| | interval 250 ms | interval 100 ms |
|---|---|---|
| check period | ~455 ms | ~305 ms |
| check (decode + detector) | 50-58 ms avg | 49 ms avg |
| stream | 130 frames / 20 s (6.5 fps) | 176 / 30 s (5.9 fps), 110 / 20 s (5.5 fps) |
| LED trigger after capture | 92-100 ms (298 ms once, at boot) | not measured (no movement during the run) |

LED task wake-up was 0 ms late over a full finder round while streaming.
With the LED finder build (all free GPIOs as the LED) on the board, the
owner reported the LED behaviour "looks okay now".
