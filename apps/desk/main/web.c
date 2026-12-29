/*
 * The desk page and its JSON API on port 80.
 *
 * Security (docs/desk.md): no login. Anything that moves or changes the
 * desk is POST with Content-Type: application/json and there are no CORS
 * headers, so a link, an image tag or a plain HTML form on some other web
 * page cannot move the desk (a cross-site JSON POST needs a CORS preflight,
 * which this server never answers). Do not expose it to the internet.
 */
#include "web.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "cJSON.h"
#include "daylog.h"
#include "desk.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "lwip/sockets.h"
#include "sdkconfig.h"
#include "wifi.h"
#include "ota.h"
#include "led.h"
#include "linak_guard.h"
#include "esp_app_desc.h"
#include "esp_ota_ops.h"

static const char *TAG = "web";

/* web/index.html, trimmed and gzipped at build time (tools/pack_page.py) */
extern const char index_gz_start[] asm("_binary_index_html_gz_start");
extern const char index_gz_end[] asm("_binary_index_html_gz_end");

/* Only the web server task uses it, so no lock. */
static linak_guard_t s_guard;

#define MAX_BODY 256
#define RECV_S 3

#if CONFIG_DESK_MATTER
#define MATTER_JSON "true"
#else
#define MATTER_JSON "false"
#endif
#if CONFIG_DESK_LED
#define LED_JSON "true"
#else
#define LED_JSON "false"
#endif

static void json_escape(const char *s, char *out, size_t cap)
{
    size_t n = 0;
    for (; *s && n + 7 < cap; s++) {
        const unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') {
            out[n++] = '\\';
            out[n++] = (char)c;
        } else if (c < 0x20) {
            n += (size_t)snprintf(out + n, cap - n, "\\u%04x", c);
        } else {
            out[n++] = (char)c;
        }
    }
    out[n] = '\0';
}

static esp_err_t send_json(httpd_req_t *req, const char *status, const char *body)
{
    if (status) {
        httpd_resp_set_status(req, status);
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, body);
}

static esp_err_t send_error(httpd_req_t *req, const char *status, const char *msg)
{
    char buf[128];
    char esc[96];
    json_escape(msg, esc, sizeof(esc));
    snprintf(buf, sizeof(buf), "{\"ok\":false,\"error\":\"%s\"}", esc);
    return send_json(req, status, buf);
}

static bool is_json(httpd_req_t *req)
{
    char ct[48] = "";
    return httpd_req_get_hdr_value_str(req, "Content-Type", ct, sizeof(ct)) == ESP_OK &&
           strncasecmp(ct, "application/json", 16) == 0;
}

/* Read the whole body as a string. A client that promises a body and goes
 * quiet (a phone leaving the Wi-Fi) is dropped after one receive timeout
 * (RECV_S): this one task also serves everybody else's Stop. */
static bool read_body(httpd_req_t *req, char *out, size_t cap)
{
    if (req->content_len >= cap) {
        return false;
    }
    size_t got = 0;
    while (got < req->content_len) {
        const int r = httpd_req_recv(req, out + got, req->content_len - got);
        if (r <= 0) {
            /* or the server waits again for the rest before the next client */
            shutdown(httpd_req_to_sockfd(req), SHUT_RD);
            return false;
        }
        got += (size_t)r;
    }
    out[got] = '\0';
    return true;
}

/* A page's command number (see linak_guard.h): "c" its random id, "n" a
 * counter. 0 when missing, as from curl. */
static uint32_t number(const cJSON *j, const char *key)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(j, key);
    return cJSON_IsNumber(v) && v->valuedouble >= 1 && v->valuedouble <= UINT32_MAX ? (uint32_t)v->valuedouble : 0;
}

/* Read a JSON body. Rejects anything that is not Content-Type
 * application/json (see the security note at the top). */
static cJSON *read_json(httpd_req_t *req)
{
    if (!is_json(req)) {
        send_error(req, "415 Unsupported Media Type", "need Content-Type: application/json");
        return NULL;
    }
    if (req->content_len == 0 || req->content_len > MAX_BODY) {
        send_error(req, "400 Bad Request", "body missing or too long");
        return NULL;
    }
    char body[MAX_BODY + 1];
    if (!read_body(req, body, sizeof(body))) {
        send_error(req, "408 Request Timeout", "the body did not arrive");
        httpd_sess_trigger_close(req->handle, httpd_req_to_sockfd(req));
        return NULL;
    }
    cJSON *j = cJSON_Parse(body);
    if (!j || !cJSON_IsObject(j)) {
        cJSON_Delete(j);
        send_error(req, "400 Bad Request", "body is not a JSON object");
        return NULL;
    }
    return j;
}

/* ------------------------------------------------------------ GET */

static esp_err_t index_handler(httpd_req_t *req)
{
    /* The browser keeps the page but asks every time whether it is still the
     * current one; the answer changes with every firmware build. */
    char etag[20] = "\"", have[64] = "";
    esp_app_get_elf_sha256(etag + 1, 17);
    strlcat(etag, "\"", sizeof(etag));
    httpd_resp_set_hdr(req, "ETag", etag);
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    if (httpd_req_get_hdr_value_str(req, "If-None-Match", have, sizeof(have)) == ESP_OK &&
        strstr(have, etag)) {
        httpd_resp_set_status(req, "304 Not Modified");
        return httpd_resp_send(req, NULL, 0);
    }
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    return httpd_resp_send(req, index_gz_start, index_gz_end - index_gz_start);
}

static esp_err_t status_handler(httpd_req_t *req)
{
    desk_view_t v;
    desk_view(&v);
    char name[64], err[96], height[16], target[16];
    json_escape(v.name, name, sizeof(name));
    json_escape(v.last_error, err, sizeof(err));
    const bool connected = v.link == DESK_LINK_READY;
    /* No height while disconnected: the page must never show a stale one. */
    if (connected && v.have_height) {
        snprintf(height, sizeof(height), "%ld", (long)v.height_mm);
    } else {
        strlcpy(height, "null", sizeof(height));
    }
    if (v.moving) {
        snprintf(target, sizeof(target), "%ld", (long)v.target_mm);
    } else {
        strlcpy(target, "null", sizeof(target));
    }
    const esp_app_desc_t *app = esp_app_get_description();
    const esp_partition_t *running = esp_ota_get_running_partition();
    /* The build time only changes when esp_app_desc.c is recompiled; the
     * ELF SHA-256 changes on every link, so it tells builds apart. */
    char sha[17];
    esp_app_get_elf_sha256(sha, sizeof(sha));
    char json[1100];
    const int n = snprintf(
        json, sizeof(json),
        "{\"connected\":%s,\"state\":\"%s\",\"height_mm\":%s,\"speed\":%.1f,"
        "\"moving\":%s,\"target_mm\":%s,\"last_stop\":\"%s\","
        "\"limits\":{\"min_mm\":%ld,\"max_mm\":%ld},"
        "\"presets\":{\"sit_mm\":%ld,\"stand_mm\":%ld},"
        "\"base_mm\":%ld,\"base_source\":\"%s\","
        "\"desk\":{\"chosen\":%s,\"addr\":\"%s\",\"name\":\"%s\"},\"scanning\":%s,"
        "\"error\":\"%s\",\"matter\":" MATTER_JSON ","
        "\"wifi\":{\"mode\":\"%s\",\"ssid\":\"%s\",\"ip\":\"%s\"},"
        "\"firmware\":{\"version\":\"%s\",\"built\":\"%s %s\",\"slot\":\"%s\",\"sha\":\"%s\",\"led\":%s,\"led_period_ms\":%d},"
        "\"uptime_s\":%lu,\"free_heap\":%lu,\"min_free_heap\":%lu,\"largest_block\":%lu}",
        connected ? "true" : "false", desk_link_name(v.link), height,
        connected ? v.speed / 100.0 : 0.0, v.moving ? "true" : "false", target,
        linak_stop_reason_name(v.last_stop), (long)v.min_mm, (long)v.max_mm, (long)v.sit_mm,
        (long)v.stand_mm, (long)v.base_mm, v.base_source, v.chosen ? "true" : "false", v.addr,
        name, v.scanning ? "true" : "false", err,
        wifi_is_ap() ? "ap" : "sta", wifi_ssid(), wifi_ip(),
        app->version, app->date, app->time, running ? running->label : "?", sha,
        LED_JSON, led_period_ms(),
        (unsigned long)(esp_timer_get_time() / 1000000), (unsigned long)esp_get_free_heap_size(),
        (unsigned long)esp_get_minimum_free_heap_size(),
        (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
    if (n <= 0 || n >= (int)sizeof(json)) {
        return send_error(req, "500 Internal Server Error", "status too long");
    }
    return send_json(req, NULL, json);
}

/* GET /log: 24 hours in 144 letters of 10 minutes, oldest first: s low,
 * t high, - no data. "low" is null until a height was seen. */
static esp_err_t log_handler(httpd_req_t *req)
{
    char json[220];
    daylog_json(json, sizeof(json));
    return send_json(req, NULL, json);
}

/* GET /scan: desks found by the last scan (POST /scan starts one). */
static esp_err_t scan_list_handler(httpd_req_t *req)
{
    desk_found_t f[DESK_MAX_FOUND];
    const int n = desk_found(f, DESK_MAX_FOUND);
    desk_view_t v;
    desk_view(&v);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    char buf[600];  /* fits the longest possible entry (compiler-checked) */
    snprintf(buf, sizeof(buf), "{\"scanning\":%s,\"desks\":[", v.scanning ? "true" : "false");
    esp_err_t err = httpd_resp_send_chunk(req, buf, HTTPD_RESP_USE_STRLEN);
    for (int i = 0; err == ESP_OK && i < n; i++) {
        char name[64];
        json_escape(f[i].name, name, sizeof(name));
        snprintf(buf, sizeof(buf),
                 "%s{\"addr\":\"%s\",\"name\":\"%s\",\"rssi\":%d,\"addr_type\":\"%s\","
                 "\"found_by\":\"%s\"}",
                 i ? "," : "", f[i].addr, name, f[i].rssi, f[i].addr_type ? "random" : "public",
                 f[i].by_uuid ? "service" : "name");
        err = httpd_resp_send_chunk(req, buf, HTTPD_RESP_USE_STRLEN);
    }
    if (err == ESP_OK) {
        err = httpd_resp_send_chunk(req, "]}", 2);
    }
    if (err == ESP_OK) {
        err = httpd_resp_send_chunk(req, NULL, 0);
    }
    return err;
}

/* ------------------------------------------------------------ POST */

/* POST /move {"height_mm":1050} or {"preset":"sit"|"stand"} */
static esp_err_t move_handler(httpd_req_t *req)
{
    cJSON *j = read_json(req);
    if (!j) {
        return ESP_OK;
    }
    desk_view_t v;
    desk_view(&v);
    const cJSON *h = cJSON_GetObjectItemCaseSensitive(j, "height_mm");
    const cJSON *p = cJSON_GetObjectItemCaseSensitive(j, "preset");
    int32_t mm = 0;
    bool ok = true;
    const bool fresh = linak_guard_move_ok(&s_guard, number(j, "c"), number(j, "n"));
    if (cJSON_IsNumber(h)) {
        mm = (int32_t)h->valuedouble;
    } else if (cJSON_IsString(p) && strcmp(p->valuestring, "sit") == 0) {
        mm = v.sit_mm;
    } else if (cJSON_IsString(p) && strcmp(p->valuestring, "stand") == 0) {
        mm = v.stand_mm;
    } else {
        ok = false;
    }
    cJSON_Delete(j);
    if (!ok) {
        return send_error(req, "400 Bad Request", "need {\"height_mm\":N} or {\"preset\":\"sit\"|\"stand\"}");
    }
    if (!fresh) {
        ESP_LOGW(TAG, "move refused: sent before the last Stop");
        return send_error(req, "409 Conflict", "stopped");
    }
    const int32_t clamped = linak_clamp_mm(mm, v.min_mm, v.max_mm);
#if CONFIG_DESK_OTA
    if (ota_busy()) {
        return send_error(req, "409 Conflict", "a firmware update is running");
    }
#endif
    if (!desk_move_mm(clamped, "web")) {
        return send_error(req, "409 Conflict", "desk not connected");
    }
    char buf[64];
    snprintf(buf, sizeof(buf), "{\"ok\":true,\"target_mm\":%ld}", (long)clamped);
    return send_json(req, NULL, buf);
}

/* POST /stop with Content-Type: application/json. Stops first and reads the
 * body after, so Stop works with an empty or broken body. The body may carry
 * the page's command number, so an earlier move cannot run after it. */
static esp_err_t stop_handler(httpd_req_t *req)
{
    if (!is_json(req)) {
        return send_error(req, "415 Unsupported Media Type", "need Content-Type: application/json");
    }
    desk_stop("web");
    char body[MAX_BODY + 1];
    if (read_body(req, body, sizeof(body))) {
        cJSON *j = cJSON_Parse(body);
        linak_guard_stop(&s_guard, number(j, "c"), number(j, "n"));
        cJSON_Delete(j);
    }
    return send_json(req, NULL, "{\"ok\":true}");
}

/* POST /presets {"save":"sit"|"stand"} */
static esp_err_t presets_handler(httpd_req_t *req)
{
    cJSON *j = read_json(req);
    if (!j) {
        return ESP_OK;
    }
    const cJSON *s = cJSON_GetObjectItemCaseSensitive(j, "save");
    const bool ok = cJSON_IsString(s) && desk_save_preset(s->valuestring);
    cJSON_Delete(j);
    if (!ok) {
        return send_error(req, "400 Bad Request", "need {\"save\":\"sit\"|\"stand\"} and a connected desk");
    }
    return send_json(req, NULL, "{\"ok\":true}");
}

/* POST /calibrate {"height_mm":742} (tape measure now) or {"height_mm":0} (clear) */
static esp_err_t calibrate_handler(httpd_req_t *req)
{
    cJSON *j = read_json(req);
    if (!j) {
        return ESP_OK;
    }
    const cJSON *h = cJSON_GetObjectItemCaseSensitive(j, "height_mm");
    const bool ok = cJSON_IsNumber(h) && desk_calibrate((int32_t)h->valuedouble);
    cJSON_Delete(j);
    if (!ok) {
        return send_error(req, "400 Bad Request",
                          "need {\"height_mm\":N} (300-2000) with the desk connected and still");
    }
    return send_json(req, NULL, "{\"ok\":true}");
}

/* POST /scan {}: look for desks for 6 s. */
static esp_err_t scan_start_handler(httpd_req_t *req)
{
    cJSON *j = read_json(req);
    if (!j) {
        return ESP_OK;
    }
    cJSON_Delete(j);
    desk_scan();
    return send_json(req, NULL, "{\"ok\":true}");
}

/* POST /desk {"addr":"aa:bb:cc:dd:ee:ff"} from GET /scan, or {"addr":""} to forget. */
static esp_err_t desk_handler(httpd_req_t *req)
{
    cJSON *j = read_json(req);
    if (!j) {
        return ESP_OK;
    }
    const cJSON *a = cJSON_GetObjectItemCaseSensitive(j, "addr");
    const bool ok = cJSON_IsString(a) && desk_choose(a->valuestring);
    cJSON_Delete(j);
    if (!ok) {
        return send_error(req, "400 Bad Request", "need {\"addr\":\"..\"} from GET /scan");
    }
    return send_json(req, NULL, "{\"ok\":true}");
}

esp_err_t web_start(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = 80;
    /* Socket budget (docs/desk.md, CONFIG_LWIP_MAX_SOCKETS = 16): listen +
     * control + up to DESK_HTTP_CLIENTS clients; close the oldest idle
     * connection when full (decision 0007). */
    cfg.max_open_sockets = CONFIG_DESK_HTTP_CLIENTS;
    cfg.lru_purge_enable = true;
    cfg.recv_wait_timeout = RECV_S;
    cfg.max_uri_handlers = 12;
    cfg.stack_size = 6144;  /* cJSON + snprintf of /status */
    httpd_handle_t srv = NULL;
    esp_err_t err = daylog_start();
    if (err != ESP_OK) {
        return err;
    }
    err = httpd_start(&srv, &cfg);
    if (err != ESP_OK) {
        return err;
    }
    const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = index_handler},
        {.uri = "/status", .method = HTTP_GET, .handler = status_handler},
        {.uri = "/log", .method = HTTP_GET, .handler = log_handler},
        {.uri = "/scan", .method = HTTP_GET, .handler = scan_list_handler},
        {.uri = "/scan", .method = HTTP_POST, .handler = scan_start_handler},
        {.uri = "/move", .method = HTTP_POST, .handler = move_handler},
        {.uri = "/stop", .method = HTTP_POST, .handler = stop_handler},
        {.uri = "/presets", .method = HTTP_POST, .handler = presets_handler},
        {.uri = "/calibrate", .method = HTTP_POST, .handler = calibrate_handler},
        {.uri = "/desk", .method = HTTP_POST, .handler = desk_handler},
#if CONFIG_DESK_OTA
        {.uri = "/update", .method = HTTP_POST, .handler = ota_update_handler},
#endif
    };
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        httpd_register_uri_handler(srv, &routes[i]);
    }
    ESP_LOGI(TAG, "desk page on http://%s/", wifi_ip());
    return ESP_OK;
}
