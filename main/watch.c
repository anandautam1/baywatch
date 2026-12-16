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
#include "lights.h"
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
static bool s_was_over;  /* previous frame was over the area threshold */
static uint8_t s_luma;   /* mean luma of the latest thumbnail */

static SemaphoreHandle_t s_status_lock;
static watch_status_t s_status;

static void record(const motion_result_t *r)
{
    xSemaphoreTake(s_status_lock, portMAX_DELAY);
    s_status.frames = s_det.frames;
    s_status.events = s_det.events;
    s_status.last_permille = r->changed_permille;
    s_status.in_motion = r->motion;
    s_status.mean_luma = s_luma;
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
             * (measured on an M5Cam); 6 s leaves margin. One check takes the
             * pause plus ~200 ms (wait for a frame + decode, VGA, measured). */
            .warmup_frames = (uint16_t)(6000 / (CONFIG_BAYWATCH_MOTION_INTERVAL_MS + 200) + 1),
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
    s_luma = motion_mean_luma(s_gray, (size_t)w * h);
    return motion_update(&s_det, s_gray, r);
}

/* Timing of the motion loop, reported with "still watching" (ms). */
typedef struct {
    uint32_t n;
    int64_t age_sum_us, age_max_us;   /* frame capture -> we got it */
    int64_t check_sum_us, check_max_us; /* decode + detector */
} loop_timing_t;

static void timing_add(int64_t *sum, int64_t *max, int64_t v)
{
    *sum += v;
    if (v > *max) {
        *max = v;
    }
}

static void watch_task(void *arg)
{
    (void)arg;
    uint32_t failures = 0;
    loop_timing_t t = {0};
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(CONFIG_BAYWATCH_MOTION_INTERVAL_MS));
        camera_fb_t *fb = camera_grab();
        if (!fb) {
            if (++failures % 20 == 1) {
                ESP_LOGW(TAG, "frame grab failed (%lu so far)", (unsigned long)failures);
            }
            continue;
        }
        const int64_t captured_us = (int64_t)fb->timestamp.tv_sec * 1000000 + fb->timestamp.tv_usec;
        const int64_t got_us = esp_timer_get_time();
        motion_result_t r;
        const bool ok = analyse(fb, &r);
        camera_release(fb);
        if (!ok) {
            continue;
        }
        /* LED first: as soon as one frame is over the threshold (the event
         * below still needs confirm_frames in a row). Logging comes after. */
        const bool over = r.over_threshold;
        if (over || r.motion) {
            led_motion();
        }
        const int64_t led_us = esp_timer_get_time();
        if (r.motion) {
            /* Lights only on confirmed motion: a one-frame glitch may blink
             * the LED, but never switches a lamp. */
            lights_motion(s_luma);
        }
        t.n++;
        timing_add(&t.age_sum_us, &t.age_max_us, got_us - captured_us);
        timing_add(&t.check_sum_us, &t.check_max_us, led_us - got_us);
        record(&r);
        if (over && !s_was_over) {
            ESP_LOGI(TAG, "LED on: %u.%u%% changed, %lld ms after the frame was captured",
                     r.changed_permille / 10, r.changed_permille % 10,
                     (long long)((led_us - captured_us) / 1000));
        }
        s_was_over = over;
        if (r.new_event) {
            ESP_LOGW(TAG, "MOVEMENT IN THE BAY! event #%lu, %u.%u%% of the view changed (light shift %d)",
                     (unsigned long)s_det.events, r.changed_permille / 10, r.changed_permille % 10,
                     r.brightness_shift);
        }
        if (s_det.frames % 40 == 0 && t.n > 0) {
            ESP_LOGI(TAG, "still watching: %lu frames checked, %lu events; frame age avg %lld max %lld ms, check avg %lld max %lld ms",
                     (unsigned long)s_det.frames, (unsigned long)s_det.events,
                     (long long)(t.age_sum_us / t.n / 1000), (long long)(t.age_max_us / 1000),
                     (long long)(t.check_sum_us / t.n / 1000), (long long)(t.check_max_us / 1000));
            t = (loop_timing_t){0};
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
