#pragma once
#ifdef __cplusplus
extern "C" {
#endif
#include <stdbool.h>

#include "esp_err.h"

/* Join CONFIG_DESK_STA_SSID if set; otherwise (or if that fails) start the
 * BAYWATCH-DESK-XXXX access point. Starts mDNS (baywatch-desk.local) when
 * CONFIG_DESK_MDNS is on. After a successful join it keeps reconnecting. */
esp_err_t wifi_start(void);

/* Matter builds: Matter owns Wi-Fi. Only track its address for the page
 * and add the baywatch-desk.local mDNS name. */
void wifi_attach_matter(void);

bool wifi_is_ap(void);
bool wifi_connected(void);
const char *wifi_ssid(void);
const char *wifi_ip(void);

#ifdef __cplusplus
}
#endif
