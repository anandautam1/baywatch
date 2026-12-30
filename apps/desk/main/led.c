/* Heartbeat LED: on for half the period, off for the other half. It only
 * shows the firmware is alive; it says nothing about the desk. */
#include "led.h"

#include <stdlib.h>
#include <string.h>

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#if CONFIG_DESK_LED
#include "desk_tune.h" /* LED period: apps/desk/tune.conf */
#endif

#if CONFIG_DESK_LED

#if !defined(DESK_TUNE_LED_PERIOD_MS) || DESK_TUNE_LED_PERIOD_MS < 200 || DESK_TUNE_LED_PERIOD_MS > 10000
#error "LED_PERIOD_MS in apps/desk/tune.conf must be 200..10000"
#endif

static const char *TAG = "led";
#define MAX_PINS 10

static int s_pins[MAX_PINS];
static int s_count;

static void set_all(int on)
{
#if CONFIG_DESK_LED_ACTIVE_LOW
    const int level = !on;
#else
    const int level = on;
#endif
    for (int i = 0; i < s_count; i++) {
        gpio_set_level((gpio_num_t)s_pins[i], level);
    }
}

static void led_task(void *arg)
{
    (void)arg;
    const TickType_t half = pdMS_TO_TICKS(DESK_TUNE_LED_PERIOD_MS / 2);
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        set_all(1);
        vTaskDelayUntil(&wake, half);
        set_all(0);
        vTaskDelayUntil(&wake, half);
    }
}

esp_err_t led_start(void)
{
    char list[64];
    strlcpy(list, CONFIG_DESK_LED_GPIOS, sizeof(list));
    for (char *tok = strtok(list, ", "); tok && s_count < MAX_PINS; tok = strtok(NULL, ", ")) {
        const int pin = atoi(tok);
        /* 0 is the BOOT button, 1/3 the serial port, 6-11 the flash chip,
         * 34-39 are input only */
        if (pin <= 1 || pin == 3 || (pin >= 6 && pin <= 11) || pin >= 34 || !GPIO_IS_VALID_OUTPUT_GPIO(pin)) {
            ESP_LOGW(TAG, "GPIO %d skipped (not a free output pin)", pin);
            continue;
        }
        gpio_reset_pin((gpio_num_t)pin);
        gpio_set_direction((gpio_num_t)pin, GPIO_MODE_OUTPUT);
        s_pins[s_count++] = pin;
    }
    if (s_count == 0) {
        ESP_LOGW(TAG, "no LED pins in CONFIG_DESK_LED_GPIOS");
        return ESP_ERR_INVALID_ARG;
    }
    ESP_LOGI(TAG, "heartbeat every %d ms on %d pin(s): %s", DESK_TUNE_LED_PERIOD_MS, s_count,
             CONFIG_DESK_LED_GPIOS);
    return xTaskCreate(led_task, "led", 2048, NULL, 2, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

int led_period_ms(void) { return s_count ? DESK_TUNE_LED_PERIOD_MS : 0; }

#else
esp_err_t led_start(void) { return ESP_OK; }
int led_period_ms(void) { return 0; }
#endif
