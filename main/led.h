#pragma once

/* Status LED: blinks while there is movement in the bay.
 * Pin and polarity in menuconfig (Baywatch -> Status LED). */
void led_start(void);

/* Call on every frame over the motion threshold; the LED goes on at once
 * (the LED task has the highest priority) and keeps blinking for
 * CONFIG_BAYWATCH_LED_HOLD_MS after the last call. */
void led_motion(void);
