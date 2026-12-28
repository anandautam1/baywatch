#pragma once
/* Matter over Wi-Fi (CONFIG_DESK_MATTER, milestone 2): a Window Covering
 * endpoint (lift) driven through the same desk queue and safety code. */
#include "esp_err.h"
#include "sdkconfig.h"

#ifdef __cplusplus
extern "C" {
#endif

#if CONFIG_DESK_MATTER
/* Starts Matter; Matter brings up Wi-Fi itself (credentials from
 * sdkconfig.local are handed to it), so wifi_start() is not called. */
esp_err_t matter_start(void);
void matter_factory_reset(void);
#endif

#ifdef __cplusplus
}
#endif
