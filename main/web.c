#include "web.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "camera.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "watch.h"
#include "wifi.h"

static const char *TAG = "web";

extern const char index_html_start[] asm("_binary_index_html_start");
extern const char index_html_end[] asm("_binary_index_html_end");

#define BOUNDARY "baywatchframe"

/* Copy the frame out so the camera lock is not held while sending over
 * the network. Grows the buffer as needed; returns the length or 0. */
static size_t copy_frame(uint8_t **buf, size_t *cap)
{
    camera_fb_t *fb = camera_grab();
    if (!fb) {
        return 0;
    }
    size_t len = fb->len;
    if (len > *cap) {
        uint8_t *nb = realloc(*buf, len);
        if (!nb) {
            camera_release(fb);
            return 0;
        }
        *buf = nb;
        *cap = len;
    }
    memcpy(*buf, fb->buf, len);
    camera_release(fb);
    return len;
}

static esp_err_t index_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, index_html_start, index_html_end - index_html_start - 1);
}

static esp_err_t capture_handler(httpd_req_t *req)
{
    uint8_t *buf = NULL;
    size_t cap = 0;
    const size_t len = copy_frame(&buf, &cap);
    if (len == 0) {
        free(buf);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "camera not ready");
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    const esp_err_t err = httpd_resp_send(req, (const char *)buf, len);
    free(buf);
    return err;
}

static esp_err_t status_handler(httpd_req_t *req)
{
    watch_status_t w;
    watch_get_status(&w);
    char json[768];
    int n = snprintf(json, sizeof(json),
                     "{\"uptime_s\":%lu,\"camera\":%s,\"board\":\"%s\",\"psram\":%s,"
                     "\"wifi\":{\"mode\":\"%s\",\"ssid\":\"%s\",\"ip\":\"%s\"},"
                     "\"free_heap\":%lu,"
                     "\"motion\":{\"frames\":%lu,\"events\":%lu,\"permille\":%u,"
                     "\"active\":%s,\"recent\":[",
                     (unsigned long)(esp_timer_get_time() / 1000000),
                     camera_ready() ? "true" : "false", camera_board_name(),
                     camera_has_psram() ? "true" : "false", wifi_is_ap() ? "ap" : "sta",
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

static esp_err_t stream_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "multipart/x-mixed-replace;boundary=" BOUNDARY);
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    uint8_t *buf = NULL;
    size_t cap = 0;
    esp_err_t err = ESP_OK;
    ESP_LOGI(TAG, "stream viewer joined");
    while (err == ESP_OK) {
        const size_t len = copy_frame(&buf, &cap);
        if (len == 0) {
            err = ESP_FAIL;
            break;
        }
        char hdr[96];
        const int h = snprintf(hdr, sizeof(hdr),
                               "\r\n--" BOUNDARY "\r\nContent-Type: image/jpeg\r\n"
                               "Content-Length: %u\r\n\r\n",
                               (unsigned)len);
        err = httpd_resp_send_chunk(req, hdr, h);
        if (err == ESP_OK) {
            err = httpd_resp_send_chunk(req, (const char *)buf, len);
        }
    }
    free(buf);
    ESP_LOGI(TAG, "stream viewer left");
    return err;
}

esp_err_t web_start(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = 80;
    cfg.ctrl_port = 32768;
    httpd_handle_t main_srv = NULL;
    esp_err_t err = httpd_start(&main_srv, &cfg);
    if (err != ESP_OK) {
        return err;
    }
    const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = index_handler},
        {.uri = "/capture.jpg", .method = HTTP_GET, .handler = capture_handler},
        {.uri = "/status", .method = HTTP_GET, .handler = status_handler},
    };
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        httpd_register_uri_handler(main_srv, &routes[i]);
    }

    httpd_config_t scfg = HTTPD_DEFAULT_CONFIG();
    scfg.server_port = 81;
    scfg.ctrl_port = 32769;
    scfg.max_open_sockets = 3;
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
