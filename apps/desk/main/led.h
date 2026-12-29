#pragma once
/* Heartbeat LED (CONFIG_DESK_LED): blinks once every
 * CONFIG_DESK_LED_PERIOD_MS on the GPIOs in CONFIG_DESK_LED_GPIOS. */
#include "esp_err.h"

esp_err_t led_start(void);
