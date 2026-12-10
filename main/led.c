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

/* Above the web server (5) and the motion task (4): the LED task does
 * almost no work, and a blink must not wait for a JPEG decode or a log line. */
#define LED_TASK_PRIORITY 6

#if CONFIG_BAYWATCH_LED_FINDER
/* GPIOs not used by the camera on the no-PSRAM M5Cam pin map, nor by the
 * UART (1, 3), nor strapping pin 0. In finder mode all of them act as the
 * status LED, and while the bay is still they flash 1..8 times in turn. */
static const int k_pins[] = {2, 4, 12, 13, 14, 16, 32, 33};
#else
static const int k_pins[] = {CONFIG_BAYWATCH_LED_GPIO};
#endif
#define PIN_COUNT (sizeof(k_pins) / sizeof(k_pins[0]))

static volatile int64_t s_last_motion_us = INT64_MIN / 2;
static TaskHandle_t s_task;

static void pin_write(int pin, bool on)
{
    gpio_set_level(pin, LED_ACTIVE_LOW ? !on : on);
}

static void led_write(bool on)
{
    for (size_t i = 0; i < PIN_COUNT; i++) {
        pin_write(k_pins[i], on);
    }
}

static bool motion_recent(void)
{
    return esp_timer_get_time() - s_last_motion_us < (int64_t)CONFIG_BAYWATCH_LED_HOLD_MS * 1000;
}

/* Blink until CONFIG_BAYWATCH_LED_HOLD_MS after the last movement, then
 * switch off. Starts with "on", so the LED lights the moment it is called. */
static void blink_while_motion(void)
{
    bool on = false;
    while (motion_recent()) {
        on = !on;
        led_write(on);
        vTaskDelay(pdMS_TO_TICKS(BLINK_MS));
        ulTaskNotifyTake(pdTRUE, 0);  /* steady rhythm: drop extra wake-ups */
    }
    led_write(false);
}

/* Sleep up to ms (0: forever), but blink at once if led_motion() wakes us. */
static void idle_wait(uint32_t ms)
{
    if (ulTaskNotifyTake(pdTRUE, ms ? pdMS_TO_TICKS(ms) : portMAX_DELAY) > 0) {
        blink_while_motion();
    }
}

#if CONFIG_BAYWATCH_LED_FINDER
static void finder_round(void)
{
    for (size_t i = 0; i < PIN_COUNT; i++) {
        ESP_LOGI(TAG, "LED finder: GPIO %d flashes %u times", k_pins[i], (unsigned)(i + 1));
        for (size_t n = 0; n <= i; n++) {
            pin_write(k_pins[i], true);
            vTaskDelay(pdMS_TO_TICKS(250));
            pin_write(k_pins[i], false);
            idle_wait(350);
        }
        idle_wait(2000);
    }
    ESP_LOGI(TAG, "LED finder: round done, next round in 5 s");
    idle_wait(5000);
}
#endif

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
    for (;;) {
#if CONFIG_BAYWATCH_LED_FINDER
        finder_round();
#else
        idle_wait(0); /* until led_motion() */
#endif
    }
}

void led_start(void)
{
#if !CONFIG_BAYWATCH_LED_FINDER
    if (CONFIG_BAYWATCH_LED_GPIO < 0) {
        ESP_LOGI(TAG, "status LED disabled");
        return;
    }
#endif
    for (size_t i = 0; i < PIN_COUNT; i++) {
        const gpio_config_t io = {
            .pin_bit_mask = 1ULL << k_pins[i],
            .mode = GPIO_MODE_OUTPUT,
        };
        if (gpio_config(&io) != ESP_OK) {
            ESP_LOGE(TAG, "GPIO %d cannot drive an LED", k_pins[i]);
            return;
        }
    }
    led_write(false);
    xTaskCreate(led_task, "led", 2560, NULL, LED_TASK_PRIORITY, &s_task);
#if CONFIG_BAYWATCH_LED_FINDER
    ESP_LOGW(TAG, "LED finder on: GPIOs 2, 4, 12, 13, 14, 16, 32, 33 all blink on movement; "
                  "when still they flash 1..8 times in turn");
#else
    ESP_LOGI(TAG, "status LED on GPIO %d (active %s): 3 blinks = self-test",
             CONFIG_BAYWATCH_LED_GPIO, LED_ACTIVE_LOW ? "low" : "high");
#endif
}

void led_motion(void)
{
    s_last_motion_us = esp_timer_get_time();
    if (s_task) {
        xTaskNotifyGive(s_task);
    }
}
