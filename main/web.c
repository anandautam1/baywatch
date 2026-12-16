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
#include "lights.h"
#include <stdlib.h>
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
                     "\"motion\":{\"frames\":%lu,\"events\":%lu,\"permille\":%u,\"luma\":%u,"
                     "\"active\":%s,\"recent\":[",
                     (unsigned long)(esp_timer_get_time() / 1000000),
                     camera_ready() ? "true" : "false", camera_board_name(),
                     camera_has_psram() ? "true" : "false", camera_resolution(), camera_vflip() ? "true" : "false",
                     camera_hmirror() ? "true" : "false", wifi_is_ap() ? "ap" : "sta",
                     wifi_ssid(), wifi_ip(), (unsigned long)esp_get_free_heap_size(),
                     (unsigned long)w.frames, (unsigned long)w.events, w.last_permille,
                     w.mean_luma, w.in_motion ? "true" : "false");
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
    watch_relearn();  /* a flipped picture is not an intruder */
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

/* ------------------------------------------------------------ LIFX */

/* Copy s into out as JSON string content (quotes and control chars escaped). */
static void json_escape(const char *s, char *out, size_t cap)
{
    size_t n = 0;
    for (; *s && n + 7 < cap; s++) {
        const unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') {
            out[n++] = '\\';
            out[n++] = (char)c;
        } else if (c < 0x20) {
            n += snprintf(out + n, cap - n, "\\u%04x", c);
        } else {
            out[n++] = (char)c;
        }
    }
    out[n] = '\0';
}

/* GET /lights: discovered lights and the routine, as JSON. */
static esp_err_t lights_handler(httpd_req_t *req)
{
    lights_view_t *v = malloc(sizeof(*v));
    if (!v) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "no RAM");
        return ESP_FAIL;
    }
    lights_snapshot(v);
    watch_status_t w;
    watch_get_status(&w);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    char buf[320];
    int n = snprintf(buf, sizeof(buf),
                     "{\"enabled\":%s,\"scanned_s_ago\":%lld,"
                     "\"routine\":{\"enabled\":%s,\"only_dark\":%s,\"off_after_s\":%u,"
                     "\"active\":%s,\"dark\":%s,\"luma\":%u,\"dark_below\":%u},\"lights\":[",
                     v->running ? "true" : "false",
                     (long long)((v->now_ms - v->last_scan_ms) / 1000),
                     v->cfg.enabled ? "true" : "false", v->cfg.only_dark ? "true" : "false",
                     v->cfg.off_after_s, v->rt.active ? "true" : "false",
                     w.mean_luma < v->cfg.dark_luma ? "true" : "false", w.mean_luma,
                     v->cfg.dark_luma);
    esp_err_t err = httpd_resp_send_chunk(req, buf, n);
    for (size_t i = 0; err == ESP_OK && i < v->reg.count; i++) {
        const lifx_light_t *l = &v->reg.light[i];
        char id[13], label[LIFX_LABEL_SIZE * 2 + 1], ip[16];
        lifx_target_to_id(l->target, id);
        json_escape(l->have_state ? l->state.label : "", label, sizeof(label));
        const uint8_t *b = (const uint8_t *)&l->ip;  /* network byte order */
        snprintf(ip, sizeof(ip), "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
        n = snprintf(buf, sizeof(buf),
                     "%s{\"id\":\"%s\",\"label\":\"%s\",\"ip\":\"%s\",\"online\":%s,"
                     "\"known\":%s,\"on\":%s,\"brightness\":%u,\"kelvin\":%u,"
                     "\"picked\":%s,\"routine_on\":%s}",
                     i ? "," : "", id, label, ip,
                     lifx_light_online(l, v->now_ms) ? "true" : "false",
                     l->have_state ? "true" : "false", l->state.power ? "true" : "false",
                     lifx_brightness_percent(l->state.color.brightness), l->state.color.kelvin,
                     l->in_routine ? "true" : "false", l->routine_on ? "true" : "false");
        err = httpd_resp_send_chunk(req, buf, n);
    }
    free(v);
    if (err == ESP_OK) {
        err = httpd_resp_send_chunk(req, "]}", 2);
    }
    if (err == ESP_OK) {
        err = httpd_resp_send_chunk(req, NULL, 0);
    }
    return err;
}

static bool query_int(const char *q, const char *key, int *out)
{
    char v[8];
    if (httpd_query_key_value(q, key, v, sizeof(v)) != ESP_OK || !v[0]) {
        return false;
    }
    char *end;
    const long x = strtol(v, &end, 10);
    if (*end || x < 0 || x > 100000) {
        return false;
    }
    *out = (int)x;
    return true;
}

static esp_err_t send_ok(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

/* GET /lights/set?id=d073d5xxxxxx&power=0|1&brightness=0..100 */
static esp_err_t lights_set_handler(httpd_req_t *req)
{
    char q[80] = "", id[16] = "";
    int power, brightness;
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK ||
        httpd_query_key_value(q, "id", id, sizeof(id)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "need id=<12 hex>");
        return ESP_FAIL;
    }
    bool ok = true, any = false;
    if (query_int(q, "brightness", &brightness)) {
        ok = ok && lights_set_brightness(id, (uint8_t)(brightness > 100 ? 100 : brightness));
        any = true;
    }
    if (query_int(q, "power", &power)) {
        ok = ok && lights_set_power(id, power != 0);
        any = true;
    }
    if (!any || !ok) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "need a valid id and power=0|1 or brightness=0..100");
        return ESP_FAIL;
    }
    return send_ok(req);
}

/* GET /lights/scan */
static esp_err_t lights_scan_handler(httpd_req_t *req)
{
    lights_scan();
    return send_ok(req);
}

/* GET /lights/routine?enabled=0|1&only_dark=0|1&off_after_s=N&id=..&pick=0|1 */
static esp_err_t lights_routine_handler(httpd_req_t *req)
{
    char q[120] = "", id[16] = "";
    int enabled = -1, only_dark = -1, off_after = -1, pick;
    httpd_req_get_url_query_str(req, q, sizeof(q));
    query_int(q, "enabled", &enabled);
    query_int(q, "only_dark", &only_dark);
    query_int(q, "off_after_s", &off_after);
    lights_set_routine(enabled < 0 ? -1 : enabled != 0, only_dark < 0 ? -1 : only_dark != 0,
                       off_after);
    if (httpd_query_key_value(q, "id", id, sizeof(id)) == ESP_OK && query_int(q, "pick", &pick) &&
        !lights_pick(id, pick != 0)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad id");
        return ESP_FAIL;
    }
    return send_ok(req);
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
        /* Let the motion task take the camera between frames. */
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
     * mDNS + 6 page clients + 3 stream clients + 1 LIFX UDP = 15. A browser keeps several
     * keep-alive connections open, so when full, close the oldest idle one
     * instead of refusing new clients. */
    cfg.max_open_sockets = 6;
    cfg.lru_purge_enable = true;
    cfg.max_uri_handlers = 12;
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
        {.uri = "/lights", .method = HTTP_GET, .handler = lights_handler},
        {.uri = "/lights/set", .method = HTTP_GET, .handler = lights_set_handler},
        {.uri = "/lights/scan", .method = HTTP_GET, .handler = lights_scan_handler},
        {.uri = "/lights/routine", .method = HTTP_GET, .handler = lights_routine_handler},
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
