#pragma once
#include "esp_err.h"

/* Port 80: /, /capture.jpg, /status. Port 81: /stream (MJPEG). */
esp_err_t web_start(void);
