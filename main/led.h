#pragma once

/* Status LED: blinks while there is movement in the bay.
 * Pin and polarity in menuconfig (Baywatch -> Status LED). */
void led_start(void);

/* Call on every frame that shows movement; the LED keeps blinking for
 * CONFIG_BAYWATCH_LED_HOLD_MS after the last call. */
void led_motion(void);
