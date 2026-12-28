#pragma once
#include "esp_err.h"

/* SSD1306 128x64 over I2C (CONFIG_DESK_OLED). Shows the height in cm in
 * large digits, an arrow while moving, and "NO DESK" when disconnected.
 * Reads desk_view() only. Does nothing when CONFIG_DESK_OLED is off. */
esp_err_t display_start(void);
