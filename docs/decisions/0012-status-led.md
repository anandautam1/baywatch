# 0012: Status LED on GPIO 14, blinking on movement

- **Status:** accepted; the pin is not yet confirmed by eye
- **Date:** 2026-12-10

## Context
The owner wants the camera itself to show movement. M5Stack's docs list the
M5Camera LED on IO14 for models A and B, and also say some reserved parts
are not fitted.

## Decision
`led.c`: GPIO from menuconfig (default 14, -1 disables), active-high by
default with an active-low option. Three blinks at boot as a self-test; while
movement was seen in the last 2 s it blinks at about 3 Hz.

## Alternatives considered
- Hard-coding GPIO 14: wrong for boards where the LED is elsewhere or absent.

## Consequences
If the LED is lit when idle, set `BAYWATCH_LED_ACTIVE_LOW`. If nothing
blinks at boot, the LED is not on GPIO 14 or not fitted.

## Evidence
The LED task starts (`status LED on GPIO 14 (active high)`); whether it
lights has to be confirmed by looking at the board.
Source: [M5Camera docs](https://docs.m5stack.com/en/unit/m5camera).
