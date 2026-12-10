#include "watch.h"

#include <stdlib.h>
#include <string.h>

#include "camera.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "img_converters.h"
#include "led.h"
#include "motion.h"

static const char *TAG = "bay";

/* Frames are decoded at 1/8 scale (VGA -> 80x60, SVGA -> 100x75), then
 * averaged over k x k boxes until they fit the detector (SVGA -> 50x37).
 * The decode buffer is sized from the first frame. */
static uint8_t *s_rgb;
static size_t s_rgb_size;
static uint8_t s_box = 1;
static uint8_t s_gray[MOTION_MAX_PIXELS];
static motion_detector_t s_det;
static bool s_det_ready;
static volatile bool s_relearn;

static SemaphoreHandle_t s_status_lock;
static watch_status_t s_status;

static void record(const motion_result_t *r)
{
    xSemaphoreTake(s_status_lock, portMAX_DELAY);
    s_status.frames = s_det.frames;
    s_status.events = s_det.events;
    s_status.last_permille = r->changed_permille;
    s_status.in_motion = r->motion;
    if (r->new_event) {
        memmove(&s_status.event_uptime_s[1], &s_status.event_uptime_s[0],
                sizeof(s_status.event_uptime_s[0]) * (WATCH_EVENT_LOG - 1));
        memmove(&s_status.event_permille[1], &s_status.event_permille[0],
                sizeof(s_status.event_permille[0]) * (WATCH_EVENT_LOG - 1));
        s_status.event_uptime_s[0] = (uint32_t)(esp_timer_get_time() / 1000000);
        s_status.event_permille[0] = r->changed_permille;
        if (s_status.event_count < WATCH_EVENT_LOG) {
            s_status.event_count++;
        }
    }
    xSemaphoreGive(s_status_lock);
}

static bool analyse(camera_fb_t *fb, motion_result_t *r)
{
    const uint16_t dw = fb->width / 8, dh = fb->height / 8;  /* decoded size */
    if (!s_rgb) {
        s_rgb_size = (size_t)dw * dh * 2;
        s_rgb = malloc(s_rgb_size);
        if (!s_rgb) {
            ESP_LOGE(TAG, "no RAM for a %ux%u thumbnail", dw, dh);
            return false;
        }
        s_box = motion_box_factor(dw, dh);
    }
    if ((size_t)dw * dh * 2 > s_rgb_size || s_box == 0) {
        return false;  /* frame size changed under us; skip */
    }
    if (!jpg2rgb565_bounded(fb->buf, fb->len, s_rgb, s_rgb_size, JPEG_IMAGE_SCALE_1_8)) {
        return false;
    }
    const uint16_t w = dw / s_box, h = dh / s_box;
    if (s_relearn) {
        s_relearn = false;
        s_det_ready = false;  /* keeps the event count in s_status */
    }
    if (!s_det_ready) {
        const motion_config_t cfg = {
            .width = w,
            .height = h,
            .pixel_threshold = CONFIG_BAYWATCH_MOTION_PIXEL_THRESHOLD,
            .area_permille = CONFIG_BAYWATCH_MOTION_AREA_PERMILLE,
            .learn_shift = CONFIG_BAYWATCH_MOTION_LEARN_SHIFT,
            /* The OV2640 auto exposure / white balance needs ~5 s to settle
             * (measured on an M5Cam); 6 s leaves margin. */
            .warmup_frames = (uint16_t)(6000 / CONFIG_BAYWATCH_MOTION_INTERVAL_MS + 1),
            .confirm_frames = 2,
        };
        const uint32_t events = s_det.events;
        s_det_ready = motion_init(&s_det, &cfg);
        s_det.events = events;
        if (!s_det_ready) {
            return false;
        }
        ESP_LOGI(TAG, "watching the bay: %ux%u thumbnails", w, h);
    }
    motion_rgb565le_to_gray_boxed(s_rgb, dw, dh, s_box, s_gray);
    return motion_update(&s_det, s_gray, r);
}

static void watch_task(void *arg)
{
    (void)arg;
    uint32_t failures = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(CONFIG_BAYWATCH_MOTION_INTERVAL_MS));
        camera_fb_t *fb = camera_grab();
        if (!fb) {
            if (++failures % 20 == 1) {
                ESP_LOGW(TAG, "frame grab failed (%lu so far)", (unsigned long)failures);
            }
            continue;
        }
        motion_result_t r;
        const bool ok = analyse(fb, &r);
        camera_release(fb);
        if (!ok) {
            continue;
        }
        record(&r);
        if (r.motion) {
            led_motion();
        }
        if (r.new_event) {
            ESP_LOGW(TAG, "MOVEMENT IN THE BAY! event #%lu, %u.%u%% of the view changed (light shift %d)",
                     (unsigned long)s_det.events, r.changed_permille / 10, r.changed_permille % 10,
                     r.brightness_shift);
        }
        if (s_det.frames % 240 == 0) {
            ESP_LOGI(TAG, "still watching: %lu frames checked, %lu events",
                     (unsigned long)s_det.frames, (unsigned long)s_det.events);
        }
    }
}

void watch_start(void)
{
    s_status_lock = xSemaphoreCreateMutex();
    xTaskCreatePinnedToCore(watch_task, "baywatch", 6144, NULL, 4, NULL, 1);
}

void watch_get_status(watch_status_t *out)
{
    xSemaphoreTake(s_status_lock, portMAX_DELAY);
    *out = s_status;
    xSemaphoreGive(s_status_lock);
}

void watch_relearn(void)
{
    s_relearn = true;
}
