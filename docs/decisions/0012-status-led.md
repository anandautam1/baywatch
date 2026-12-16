# 0012: Status LED on GPIO 14, blinking on movement

- **Status:** accepted; GPIO 14 did not light on the owner's M5Cam, pin being identified (see below and 0016)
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

**Update 2026-12-10:** on the owner's M5Cam nothing lit on GPIO 14 (no
self-test blinks). `BAYWATCH_LED_FINDER` was added: all free GPIOs (2, 4, 12,
13, 14, 16, 32, 33) act as the LED and blink on movement, and while the bay
is still they flash 1..8 times in turn, so the owner can count the flashes
and name the pin. With that build the owner reported the LED "looks okay now".
The default stays GPIO 14 until the count is known. Reaction time:
{doc}`0016-led-fast-trigger`.
Source: [M5Camera docs](https://docs.m5stack.com/en/unit/m5camera).
