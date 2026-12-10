#include "web.h"

#include <stdio.h>
#include <string.h>

#include "camera.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "watch.h"
#include "wifi.h"

static const char *TAG = "web";

extern const char index_html_start[] asm("_binary_index_html_start");
extern const char index_html_end[] asm("_binary_index_html_end");

#define BOUNDARY "baywatchframe"

static esp_err_t index_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, index_html_start, index_html_end - index_html_start - 1);
}

/* Frames are sent straight from the camera buffer (no copy: at VGA/SVGA a
 * copy would not fit in RAM without PSRAM). camera_grab() holds the camera
 * lock until camera_release(). */
static esp_err_t capture_handler(httpd_req_t *req)
{
    camera_fb_t *fb = camera_grab();
    if (!fb) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "camera not ready");
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    const esp_err_t err = httpd_resp_send(req, (const char *)fb->buf, fb->len);
    camera_release(fb);
    return err;
}

static esp_err_t status_handler(httpd_req_t *req)
{
    watch_status_t w;
    watch_get_status(&w);
    char json[768];
    int n = snprintf(json, sizeof(json),
                     "{\"uptime_s\":%lu,\"camera\":%s,\"board\":\"%s\",\"psram\":%s,\"resolution\":\"%s\",\"vflip\":%s,\"hmirror\":%s,"
                     "\"wifi\":{\"mode\":\"%s\",\"ssid\":\"%s\",\"ip\":\"%s\"},"
                     "\"free_heap\":%lu,"
                     "\"motion\":{\"frames\":%lu,\"events\":%lu,\"permille\":%u,"
                     "\"active\":%s,\"recent\":[",
                     (unsigned long)(esp_timer_get_time() / 1000000),
                     camera_ready() ? "true" : "false", camera_board_name(),
                     camera_has_psram() ? "true" : "false", camera_resolution(), camera_vflip() ? "true" : "false",
                     camera_hmirror() ? "true" : "false", wifi_is_ap() ? "ap" : "sta",
                     wifi_ssid(), wifi_ip(), (unsigned long)esp_get_free_heap_size(),
                     (unsigned long)w.frames, (unsigned long)w.events, w.last_permille,
                     w.in_motion ? "true" : "false");
    for (int i = 0; i < w.event_count && n > 0 && n < (int)sizeof(json); i++) {
        n += snprintf(json + n, sizeof(json) - n, "%s{\"uptime_s\":%lu,\"permille\":%u}",
                      i ? "," : "", (unsigned long)w.event_uptime_s[i], w.event_permille[i]);
    }
    if (n > 0 && n < (int)sizeof(json)) {
        n += snprintf(json + n, sizeof(json) - n, "]}}");
    }
    if (n <= 0 || n >= (int)sizeof(json)) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "status too long");
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, json, n);
}

/* GET /orientation?vflip=0|1&hmirror=0|1 */
static esp_err_t orientation_handler(httpd_req_t *req)
{
    char q[48] = "", v[4] = "", m[4] = "";
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK ||
        httpd_query_key_value(q, "vflip", v, sizeof(v)) != ESP_OK ||
        httpd_query_key_value(q, "hmirror", m, sizeof(m)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "need vflip=0|1&hmirror=0|1");
        return ESP_FAIL;
    }
    watch_relearn();  /* a flipped picture is not a swimmer */
    if (camera_set_orientation(v[0] == '1', m[0] == '1') != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "could not set orientation");
        return ESP_FAIL;
    }
    char json[48];
    const int n = snprintf(json, sizeof(json), "{\"vflip\":%s,\"hmirror\":%s}",
                           camera_vflip() ? "true" : "false", camera_hmirror() ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, json, n);
}

static esp_err_t stream_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "multipart/x-mixed-replace;boundary=" BOUNDARY);
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    esp_err_t err = ESP_OK;
    ESP_LOGI(TAG, "stream viewer joined");
    while (err == ESP_OK) {
        camera_fb_t *fb = camera_grab();
        if (!fb) {
            err = ESP_FAIL;
            break;
        }
        char hdr[96];
        const int h = snprintf(hdr, sizeof(hdr),
                               "\r\n--" BOUNDARY "\r\nContent-Type: image/jpeg\r\n"
                               "Content-Length: %u\r\n\r\n",
                               (unsigned)fb->len);
        err = httpd_resp_send_chunk(req, hdr, h);
        if (err == ESP_OK) {
            err = httpd_resp_send_chunk(req, (const char *)fb->buf, fb->len);
        }
        camera_release(fb);
        /* Let the lifeguard task take the camera between frames. */
        vTaskDelay(1);
    }
    ESP_LOGI(TAG, "stream viewer left");
    return err;
}

esp_err_t web_start(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = 80;
    cfg.ctrl_port = 32768;
    /* Socket budget (CONFIG_LWIP_MAX_SOCKETS = 16): 2 listen + 2 control +
     * mDNS + 6 page clients + 3 stream clients. A browser keeps several
     * keep-alive connections open, so when full, close the oldest idle one
     * instead of refusing new clients. */
    cfg.max_open_sockets = 6;
    cfg.lru_purge_enable = true;
    httpd_handle_t main_srv = NULL;
    esp_err_t err = httpd_start(&main_srv, &cfg);
    if (err != ESP_OK) {
        return err;
    }
    const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = index_handler},
        {.uri = "/capture.jpg", .method = HTTP_GET, .handler = capture_handler},
        {.uri = "/status", .method = HTTP_GET, .handler = status_handler},
        {.uri = "/orientation", .method = HTTP_GET, .handler = orientation_handler},
    };
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        httpd_register_uri_handler(main_srv, &routes[i]);
    }

    httpd_config_t scfg = HTTPD_DEFAULT_CONFIG();
    scfg.server_port = 81;
    scfg.ctrl_port = 32769;
    scfg.max_open_sockets = 3;
    scfg.lru_purge_enable = true;
    httpd_handle_t stream_srv = NULL;
    err = httpd_start(&stream_srv, &scfg);
    if (err != ESP_OK) {
        return err;
    }
    const httpd_uri_t stream = {.uri = "/stream", .method = HTTP_GET, .handler = stream_handler};
    httpd_register_uri_handler(stream_srv, &stream);
    ESP_LOGI(TAG, "web up: page on :80, stream on :81/stream");
    return ESP_OK;
}
