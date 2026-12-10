#include "led.h"

#include <stdbool.h>

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

static const char *TAG = "led";

#define BLINK_MS 150

#if CONFIG_BAYWATCH_LED_ACTIVE_LOW
#define LED_ACTIVE_LOW 1
#else
#define LED_ACTIVE_LOW 0
#endif

static volatile int64_t s_last_motion_us = INT64_MIN / 2;

static void led_write(bool on)
{
    const bool level = LED_ACTIVE_LOW ? !on : on;
    gpio_set_level(CONFIG_BAYWATCH_LED_GPIO, level);
}

static void led_task(void *arg)
{
    (void)arg;
    /* Self-test: three blinks at boot, so you can see which LED it is. */
    for (int i = 0; i < 3; i++) {
        led_write(true);
        vTaskDelay(pdMS_TO_TICKS(200));
        led_write(false);
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    bool on = false;
    for (;;) {
        const bool active =
            esp_timer_get_time() - s_last_motion_us < (int64_t)CONFIG_BAYWATCH_LED_HOLD_MS * 1000;
        on = active ? !on : false;
        led_write(on);
        vTaskDelay(pdMS_TO_TICKS(BLINK_MS));
    }
}

void led_start(void)
{
    if (CONFIG_BAYWATCH_LED_GPIO < 0) {
        ESP_LOGI(TAG, "status LED disabled");
        return;
    }
    const gpio_config_t io = {
        .pin_bit_mask = 1ULL << CONFIG_BAYWATCH_LED_GPIO,
        .mode = GPIO_MODE_OUTPUT,
    };
    if (gpio_config(&io) != ESP_OK) {
        ESP_LOGE(TAG, "GPIO %d cannot drive an LED", CONFIG_BAYWATCH_LED_GPIO);
        return;
    }
    led_write(false);
    xTaskCreate(led_task, "led", 2048, NULL, 2, NULL);
    ESP_LOGI(TAG, "status LED on GPIO %d (active %s): 3 blinks = self-test",
             CONFIG_BAYWATCH_LED_GPIO, LED_ACTIVE_LOW ? "low" : "high");
}

void led_motion(void)
{
    s_last_motion_us = esp_timer_get_time();
}
