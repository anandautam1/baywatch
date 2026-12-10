#include "camera.h"

#include "esp_log.h"
#include "sdkconfig.h"
#if CONFIG_SPIRAM
#include "esp_psram.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "m5cam_board.h"

static const char *TAG = "camera";

static SemaphoreHandle_t s_lock;
static const m5cam_pinmap_t *s_board;
static bool s_psram;

static camera_config_t config_for(const m5cam_pinmap_t *m, bool psram)
{
    camera_config_t c = {
        .pin_pwdn = m->pwdn,
        .pin_reset = m->reset,
        .pin_xclk = m->xclk,
        .pin_sccb_sda = m->sda,
        .pin_sccb_scl = m->scl,
        .pin_d0 = m->d[0], .pin_d1 = m->d[1], .pin_d2 = m->d[2], .pin_d3 = m->d[3],
        .pin_d4 = m->d[4], .pin_d5 = m->d[5], .pin_d6 = m->d[6], .pin_d7 = m->d[7],
        .pin_vsync = m->vsync,
        .pin_href = m->href,
        .pin_pclk = m->pclk,
        .xclk_freq_hz = 20000000,
        .ledc_timer = LEDC_TIMER_0,
        .ledc_channel = LEDC_CHANNEL_0,
        .pixel_format = PIXFORMAT_JPEG,
        /* VGA fits only with PSRAM; QVGA JPEG fits in internal RAM. */
        .frame_size = psram ? FRAMESIZE_VGA : FRAMESIZE_QVGA,
        .jpeg_quality = 12,
        .fb_count = psram ? 2 : 1,
        .fb_location = psram ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM,
        .grab_mode = psram ? CAMERA_GRAB_LATEST : CAMERA_GRAB_WHEN_EMPTY,
    };
    return c;
}

static bool frame_is_jpeg(const camera_fb_t *fb)
{
    return fb && fb->len > 100 && fb->buf[0] == 0xFF && fb->buf[1] == 0xD8;
}

esp_err_t camera_start(void)
{
    s_lock = xSemaphoreCreateMutex();
#if CONFIG_SPIRAM
    s_psram = esp_psram_is_initialized();
#else
    s_psram = false;
#endif
    ESP_LOGI(TAG, "PSRAM: %s", s_psram ? "yes" : "no");

    const m5cam_pinmap_t *cands[8];
    const size_t n = m5cam_board_candidates(s_psram, cands, 8);

    for (size_t i = 0; i < n; i++) {
        ESP_LOGI(TAG, "trying pin map %u/%u: %s", (unsigned)(i + 1), (unsigned)n, cands[i]->name);
        camera_config_t cfg = config_for(cands[i], s_psram);
        esp_err_t err = esp_camera_init(&cfg);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "  no sensor (%s)", esp_err_to_name(err));
            continue;
        }
        bool ok = false;
        for (int attempt = 0; attempt < 3 && !ok; attempt++) {
            camera_fb_t *fb = esp_camera_fb_get();
            ok = frame_is_jpeg(fb);
            if (fb) {
                esp_camera_fb_return(fb);
            }
        }
        if (ok) {
            s_board = cands[i];
            sensor_t *s = esp_camera_sensor_get();
            if (s) {
                ESP_LOGI(TAG, "sensor PID 0x%02x on %s", s->id.PID, s_board->name);
            }
            return ESP_OK;
        }
        ESP_LOGW(TAG, "  sensor found but frames are not JPEG; next map");
        esp_camera_deinit();
    }
    ESP_LOGE(TAG, "no working camera pin map");
    return ESP_ERR_NOT_FOUND;
}

bool camera_ready(void)
{
    return s_board != NULL;
}

const char *camera_board_name(void)
{
    return s_board ? s_board->name : "none";
}

bool camera_has_psram(void)
{
    return s_psram;
}

camera_fb_t *camera_grab(void)
{
    if (!s_board) {
        return NULL;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) {
        xSemaphoreGive(s_lock);
    }
    return fb;
}

void camera_release(camera_fb_t *fb)
{
    if (fb) {
        esp_camera_fb_return(fb);
        xSemaphoreGive(s_lock);
    }
}
