#pragma once
/* Heartbeat LED (CONFIG_DESK_LED): blinks once every
 * LED_PERIOD_MS (apps/desk/tune.conf) on the GPIOs in CONFIG_DESK_LED_GPIOS. */
#include "esp_err.h"

esp_err_t led_start(void);

/* Blink period in ms (from tune.conf), or 0 when the LED is off. */
int led_period_ms(void);
