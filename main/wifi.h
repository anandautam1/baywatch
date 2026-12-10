#pragma once
#include <stdbool.h>

#include "esp_err.h"

/* Join CONFIG_BAYWATCH_STA_SSID if set; otherwise (or if that fails) start
 * the BAYWATCH-XXXX access point. Also starts mDNS. */
esp_err_t wifi_start(void);

bool wifi_is_ap(void);
const char *wifi_ssid(void);
const char *wifi_ip(void);
