/*
 * Baywatch Desk: a classic ESP32 that holds the only Bluetooth connection to
 * a Linak standing desk and lets every phone in the house use it, through a
 * web page (and, with CONFIG_DESK_MATTER, Matter over Wi-Fi).
 *
 * Separate firmware from the camera (decision 0018). Never moves the desk at
 * boot: the only things that start a move are POST /move and Matter
 * commands.
 */
#include <stdio.h>

#include "button.h"
#include "desk.h"
#include "display.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "led.h"
#include "matter.h"
#include "ota.h"
#include "nvs_flash.h"
#include "sdkconfig.h"
#include "web.h"
#include "wifi.h"

static const char *TAG = "baywatch-desk";

void app_main(void)
{
    printf("\n  B A Y W A T C H   D E S K   [=]  Linak desk hub\n\n");

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

#if CONFIG_DESK_BOOT_RESET
    if (button_start() != ESP_OK) {
        ESP_LOGW(TAG, "BOOT button unavailable");
    }
#endif
    ESP_ERROR_CHECK(desk_start());
#if CONFIG_DESK_MATTER
    ESP_ERROR_CHECK(matter_start());
#else
    ESP_ERROR_CHECK(wifi_start());
#endif
#if CONFIG_DESK_WEB
    ESP_ERROR_CHECK(web_start());
#endif
#if CONFIG_DESK_OTA
    ota_confirm_when_online();
#endif
#if CONFIG_DESK_LED
    if (led_start() != ESP_OK) {
        ESP_LOGW(TAG, "LED unavailable");
    }
#endif
    if (display_start() != ESP_OK) {
        ESP_LOGW(TAG, "display unavailable: everything else still works");
    }
    ESP_LOGI(TAG, "free RAM: %u bytes (largest block %u, minimum so far %u)",
             (unsigned)esp_get_free_heap_size(),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT),
             (unsigned)esp_get_minimum_free_heap_size());
}
