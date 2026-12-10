/*
 * Baywatch: an ESP32 lifeguard tower for the M5Stack M5Cam.
 *
 * Streams the camera over Wi-Fi and watches for motion ("swimmers").
 */
#include <stdio.h>

#include "camera.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "nvs_flash.h"
#include "watch.h"
#include "web.h"
#include "wifi.h"

static const char *TAG = "baywatch";

static void banner(void)
{
    printf("\n"
           "  ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~\n"
           "    B A Y W A T C H    ( O )  lifeguard tower\n"
           "  ~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~\n"
           "         reporting for duty on the M5Cam\n\n");
}

void app_main(void)
{
    banner();

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    if (camera_start() != ESP_OK) {
        ESP_LOGE(TAG, "camera offline: the page and /status still work");
    }

    ESP_ERROR_CHECK(wifi_start());
    watch_start();
    ESP_ERROR_CHECK(web_start());

    ESP_LOGI(TAG, "free RAM: %u bytes (largest block %u)", (unsigned)esp_get_free_heap_size(),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
    if (wifi_is_ap()) {
        ESP_LOGI(TAG, "tower ready: join \"%s\" and open http://%s/", wifi_ssid(), wifi_ip());
    } else {
        ESP_LOGI(TAG, "tower ready on \"%s\": open http://%s/", wifi_ssid(), wifi_ip());
    }
}
