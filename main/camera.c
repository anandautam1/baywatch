#include "camera.h"

#include "esp_log.h"
#include "sdkconfig.h"
#if CONFIG_SPIRAM
#include "esp_psram.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "m5cam_board.h"
#include "nvs.h"

static const char *TAG = "camera";

static SemaphoreHandle_t s_lock;
static const m5cam_pinmap_t *s_board;
static bool s_psram;

/* Sizes from smallest to largest; the camera steps down this list when a
 * frame buffer does not fit in RAM. */
static const struct {
    framesize_t size;
    const char *name;
} k_sizes[] = {
    {FRAMESIZE_QVGA, "QVGA 320x240"},  {FRAMESIZE_VGA, "VGA 640x480"},
    {FRAMESIZE_SVGA, "SVGA 800x600"},  {FRAMESIZE_XGA, "XGA 1024x768"},
    {FRAMESIZE_HD, "HD 1280x720"},     {FRAMESIZE_SXGA, "SXGA 1280x1024"},
    {FRAMESIZE_UXGA, "UXGA 1600x1200"},
};

static int configured_size_index(void)
{
#if CONFIG_BAYWATCH_FRAME_QVGA
    return 0;
#elif CONFIG_BAYWATCH_FRAME_VGA
    return 1;
#elif CONFIG_BAYWATCH_FRAME_SVGA
    return 2;
#elif CONFIG_BAYWATCH_FRAME_XGA
    return 3;
#elif CONFIG_BAYWATCH_FRAME_HD
    return 4;
#elif CONFIG_BAYWATCH_FRAME_SXGA
    return 5;
#else
    return 6;
#endif
}

static int s_size_index = -1;

static camera_config_t config_for(const m5cam_pinmap_t *m, bool psram, framesize_t size)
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
        .frame_size = size,
        .jpeg_quality = CONFIG_BAYWATCH_JPEG_QUALITY,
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

static bool frames_ok(void)
{
    for (int attempt = 0; attempt < 3; attempt++) {
        camera_fb_t *fb = esp_camera_fb_get();
        const bool ok = frame_is_jpeg(fb);
        if (fb) {
            esp_camera_fb_return(fb);
        }
        if (ok) {
            return true;
        }
    }
    return false;
}

/* Orientation (vertical flip, horizontal mirror), saved in NVS so it
 * survives a reboot. Set from the web page. */
#define NVS_NS "baywatch"
static bool s_vflip, s_hmirror;

static void apply_orientation(void)
{
    sensor_t *s = esp_camera_sensor_get();
    if (s) {
        s->set_vflip(s, s_vflip);
        s->set_hmirror(s, s_hmirror);
    }
}

static void load_orientation(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        uint8_t v = 0, m = 0;
        nvs_get_u8(h, "vflip", &v);
        nvs_get_u8(h, "hmirror", &m);
        nvs_close(h);
        s_vflip = v;
        s_hmirror = m;
    }
    apply_orientation();
    ESP_LOGI(TAG, "orientation: vflip %d, mirror %d", s_vflip, s_hmirror);
}

esp_err_t camera_set_orientation(bool vflip, bool hmirror)
{
    if (!s_board) {
        return ESP_ERR_INVALID_STATE;
    }
    s_vflip = vflip;
    s_hmirror = hmirror;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    apply_orientation();
    xSemaphoreGive(s_lock);
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        nvs_set_u8(h, "vflip", vflip);
        nvs_set_u8(h, "hmirror", hmirror);
        err = nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI(TAG, "orientation set: vflip %d, mirror %d (%s)", vflip, hmirror,
             err == ESP_OK ? "saved" : esp_err_to_name(err));
    return err;
}

bool camera_vflip(void)
{
    return s_vflip;
}

bool camera_hmirror(void)
{
    return s_hmirror;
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
    int want = configured_size_index();
    if (!s_psram && want > 1) {
        /* Measured on an M5Cam: SVGA's 96 KB buffer fits, but it leaves
         * ~24 KB of RAM with Wi-Fi up and the stream stalls (EV-EOF-OVF). */
        ESP_LOGW(TAG, "%s needs PSRAM; using %s", k_sizes[want].name, k_sizes[1].name);
        want = 1;
    }

    for (size_t i = 0; i < n; i++) {
        ESP_LOGI(TAG, "trying pin map %u/%u: %s", (unsigned)(i + 1), (unsigned)n, cands[i]->name);
        for (int sz = want; sz >= 0; sz--) {
            camera_config_t cfg = config_for(cands[i], s_psram, k_sizes[sz].size);
            const esp_err_t err = esp_camera_init(&cfg);
            if (err == ESP_FAIL && sz > 0) {
                /* Sensor found, frame buffer did not fit: one size down. */
                ESP_LOGW(TAG, "  %s does not fit in RAM; trying %s", k_sizes[sz].name,
                         k_sizes[sz - 1].name);
                continue;
            }
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "  no sensor (%s)", esp_err_to_name(err));
                break;
            }
            if (!frames_ok()) {
                ESP_LOGW(TAG, "  sensor found but frames are not JPEG; next map");
                esp_camera_deinit();
                break;
            }
            s_board = cands[i];
            s_size_index = sz;
            load_orientation();
            sensor_t *s = esp_camera_sensor_get();
            ESP_LOGI(TAG, "sensor PID 0x%02x on %s, %s, JPEG quality %d", s ? s->id.PID : 0,
                     s_board->name, k_sizes[sz].name, CONFIG_BAYWATCH_JPEG_QUALITY);
            if (sz != want) {
                ESP_LOGW(TAG, "configured %s did not fit; running at %s", k_sizes[want].name,
                         k_sizes[sz].name);
            }
            return ESP_OK;
        }
    }
    ESP_LOGE(TAG, "no working camera pin map");
    return ESP_ERR_NOT_FOUND;
}

const char *camera_resolution(void)
{
    return s_size_index >= 0 ? k_sizes[s_size_index].name : "none";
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
