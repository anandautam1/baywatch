#include "daylog.h"

#include <stdio.h>

#include "desk.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "linak_day.h"

#define SAMPLE_S 10

static SemaphoreHandle_t s_lock;
static linak_day_t s_day;

static uint32_t now_s(void) { return (uint32_t)(esp_timer_get_time() / 1000000); }

static void sample(void *arg)
{
    (void)arg;
    desk_view_t v;
    desk_view(&v);
    linak_day_pos_t pos = LINAK_DAY_UNKNOWN;
    if (v.link == DESK_LINK_READY && v.have_height && !v.moving && v.speed == 0) {
        /* the same middle line as the page's figure */
        pos = v.height_mm * 2 < v.sit_mm + v.stand_mm ? LINAK_DAY_LOW : LINAK_DAY_HIGH;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    linak_day_sample(&s_day, pos, now_s());
    xSemaphoreGive(s_lock);
}

esp_err_t daylog_start(void)
{
    s_lock = xSemaphoreCreateMutex();
    if (!s_lock) {
        return ESP_ERR_NO_MEM;
    }
    linak_day_init(&s_day, now_s());
    const esp_timer_create_args_t args = {.callback = sample, .name = "daylog"};
    esp_timer_handle_t t;
    const esp_err_t err = esp_timer_create(&args, &t);
    return err == ESP_OK ? esp_timer_start_periodic(t, SAMPLE_S * 1000000ULL) : err;
}

void daylog_json(char *out, size_t cap)
{
    char slots[LINAK_DAY_SLOTS + 1];
    xSemaphoreTake(s_lock, portMAX_DELAY);
    linak_day_text(&s_day, slots);
    const linak_day_pos_t pos = s_day.pos;
    const uint32_t since = pos == LINAK_DAY_UNKNOWN ? 0 : now_s() - s_day.since_s;
    xSemaphoreGive(s_lock);
    snprintf(out, cap, "{\"low\":%s,\"since_s\":%lu,\"slots\":\"%s\"}",
             pos == LINAK_DAY_UNKNOWN ? "null" : pos == LINAK_DAY_LOW ? "true" : "false",
             (unsigned long)since, slots);
}
