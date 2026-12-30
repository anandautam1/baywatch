#pragma once
#include "esp_err.h"

/* BOOT button (GPIO 0): hold for CONFIG_DESK_RESET_HOLD_S seconds to stop
 * the desk, erase all settings, bonds (and Matter fabrics) and restart.
 * It never moves the desk. */
esp_err_t button_start(void);
