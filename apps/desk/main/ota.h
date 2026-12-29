#pragma once
/* Firmware updates over Wi-Fi (CONFIG_DESK_OTA): POST /update with the
 * image as the body and the password from sdkconfig.local in the
 * X-OTA-Password header. Writes the other app slot, checks it, reboots into
 * it. The bootloader rolls back if the new firmware does not get back on
 * the network (ota_confirm_when_online). */
#include <stdbool.h>

#include "esp_err.h"
#include "esp_http_server.h"
#include "sdkconfig.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The /update handler (registered by web.c when CONFIG_DESK_OTA is on). */
esp_err_t ota_update_handler(httpd_req_t *req);

/* Call once at boot: if this image is new and not yet confirmed, confirm
 * it once Wi-Fi is up, or roll back to the previous one after a timeout. */
void ota_confirm_when_online(void);

/* True while an image is being received: desk_move_mm refuses moves then
 * (the web server is busy with the upload, so the page could not stop
 * them). Stop still works. */
bool ota_busy(void);

/* For /status: running slot label and whether an update is in progress. */
const char *ota_running_slot(void);
const char *ota_app_version(void);

#ifdef __cplusplus
}
#endif
