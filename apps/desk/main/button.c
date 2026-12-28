#include "button.h"

#include "desk.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "matter.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

static const char *TAG = "button";
#define BOOT_GPIO GPIO_NUM_0
#define POLL_MS 50

static void factory_reset(void)
{
    ESP_LOGW(TAG, "BOOT held %d s: factory reset (the desk is not moved)", CONFIG_DESK_RESET_HOLD_S);
    desk_stop("factory reset");
    vTaskDelay(pdMS_TO_TICKS(300));  /* let the stop go out */
#if CONFIG_DESK_MATTER
    matter_factory_reset();  /* erases NVS incl. fabrics, then restarts */
#endif
    nvs_flash_erase();
    esp_restart();
}

static void button_task(void *arg)
{
    (void)arg;
    int held_ms = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
        if (gpio_get_level(BOOT_GPIO) == 0) {
            held_ms += POLL_MS;
            if (held_ms == 1000) {
                ESP_LOGW(TAG, "BOOT held: keep holding %d s for a factory reset",
                         CONFIG_DESK_RESET_HOLD_S);
            }
            if (held_ms >= CONFIG_DESK_RESET_HOLD_S * 1000) {
                factory_reset();
            }
        } else {
            held_ms = 0;
        }
    }
}

esp_err_t button_start(void)
{
    const gpio_config_t c = {
        .pin_bit_mask = 1ULL << BOOT_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    esp_err_t err = gpio_config(&c);
    if (err != ESP_OK) {
        return err;
    }
    return xTaskCreate(button_task, "button", 2560, NULL, 2, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
