/* Firmware updates over Wi-Fi. See ota.h and docs/desk.md ("Updates over
 * Wi-Fi"). Safety: the desk is stopped first and an update is refused while
 * it is moving; the image streams into the slot that is not running, so the
 * running firmware is untouched until the new one is complete and valid. */
#include "ota.h"

#include <string.h>

#include "desk.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "wifi.h"

static const char *TAG = "ota";

#define CHUNK 4096
#define CONFIRM_TIMEOUT_S 90
#define MAX_SILENCE 5   /* receive timeouts (3 s, web.c) in a row */
#define QUIET_MS 3000

static volatile bool s_busy;
static volatile uint32_t s_ended_ms; /* when an upload last failed; 0 = never */

static uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

static esp_err_t reply(httpd_req_t *req, const char *status, const char *json)
{
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, json);
}

/* Same time whatever the input, so the password cannot be guessed a byte
 * at a time from response times. */
static bool password_ok(const char *given)
{
    const char *want = CONFIG_DESK_OTA_PASSWORD;
    const size_t n = strlen(want), m = strlen(given);
    unsigned diff = (unsigned)(n ^ m);
    for (size_t i = 0; i < m; i++) {
        diff |= (unsigned char)given[i] ^ (unsigned char)want[i % (n ? n : 1)];
    }
    return n >= 8 && diff == 0;
}

static void restart_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(500));  /* let the reply go out */
    esp_restart();
}

esp_err_t ota_update_handler(httpd_req_t *req)
{
    if (strlen(CONFIG_DESK_OTA_PASSWORD) < 8) {
        return reply(req, "403 Forbidden",
                     "{\"error\":\"updates are off: set CONFIG_DESK_OTA_PASSWORD (8+ chars) in sdkconfig.local\"}");
    }
    char given[65] = "";
    if (httpd_req_get_hdr_value_str(req, "X-OTA-Password", given, sizeof(given)) != ESP_OK ||
        !password_ok(given)) {
        ESP_LOGW(TAG, "update refused: wrong or missing password");
        vTaskDelay(pdMS_TO_TICKS(1000));  /* slow down guessing */
        return reply(req, "401 Unauthorized", "{\"error\":\"wrong or missing X-OTA-Password\"}");
    }
    char type[48] = "";
    httpd_req_get_hdr_value_str(req, "Content-Type", type, sizeof(type));
    if (strcmp(type, "application/octet-stream") != 0) {
        return reply(req, "415 Unsupported Media Type", "{\"error\":\"send the .bin as application/octet-stream\"}");
    }
    const esp_partition_t *next = esp_ota_get_next_update_partition(NULL);
    if (!next) {
        return reply(req, "500 Internal Server Error", "{\"error\":\"no second app slot\"}");
    }
    if (req->content_len == 0 || req->content_len > next->size) {
        return reply(req, "413 Content Too Large", "{\"error\":\"image empty or larger than the app slot\"}");
    }
    desk_view_t v;
    desk_view(&v);
    if (v.moving) {
        return reply(req, "409 Conflict", "{\"error\":\"desk is moving: stop it first\"}");
    }
    if (s_busy) {
        return reply(req, "409 Conflict", "{\"error\":\"an update is already running\"}");
    }
    s_busy = true;
    desk_stop("update");

    ESP_LOGI(TAG, "update: %u bytes into %s", (unsigned)req->content_len, next->label);
    esp_ota_handle_t h = 0;
    esp_err_t err = esp_ota_begin(next, OTA_WITH_SEQUENTIAL_WRITES, &h);
    if (err != ESP_OK) {
        s_busy = false;
        ESP_LOGE(TAG, "esp_ota_begin: %s", esp_err_to_name(err));
        return reply(req, "500 Internal Server Error", "{\"error\":\"could not start the update\"}");
    }
    static char buf[CHUNK];  /* static: the httpd stack is only 6 KB */
    size_t left = req->content_len, done = 0;
    int last_pct = -10, silent = 0;
    while (left > 0) {
        const int r = httpd_req_recv(req, buf, left < CHUNK ? left : CHUNK);
        /* The web server is one task: a sender that vanished without closing
         * the connection must not keep it (and Stop) waiting for ever. */
        if (r == HTTPD_SOCK_ERR_TIMEOUT && ++silent < MAX_SILENCE) {
            continue;
        }
        if (r <= 0) {
            esp_ota_abort(h);
            s_ended_ms = now_ms() | 1;
            s_busy = false;
            ESP_LOGW(TAG, "update aborted: upload cut off after %u bytes; still running the old firmware",
                     (unsigned)done);
            return ESP_FAIL;  /* connection is gone: nothing to reply to */
        }
        silent = 0;
        err = esp_ota_write(h, buf, (size_t)r);
        if (err != ESP_OK) {
            esp_ota_abort(h);
            s_ended_ms = now_ms() | 1;
            s_busy = false;
            ESP_LOGE(TAG, "esp_ota_write: %s", esp_err_to_name(err));
            return reply(req, "400 Bad Request", "{\"error\":\"not a valid firmware image for this board\"}");
        }
        left -= (size_t)r;
        done += (size_t)r;
        const int pct = (int)(done * 100 / req->content_len);
        if (pct >= last_pct + 10) {
            ESP_LOGI(TAG, "update: %d %%", pct);
            last_pct = pct;
        }
    }
    err = esp_ota_end(h);  /* checks the image: header, chip, SHA-256 */
    if (err != ESP_OK) {
        s_ended_ms = now_ms() | 1;
        s_busy = false;
        ESP_LOGE(TAG, "esp_ota_end: %s", esp_err_to_name(err));
        return reply(req, "400 Bad Request", "{\"error\":\"image failed verification; still running the old firmware\"}");
    }
    err = esp_ota_set_boot_partition(next);
    if (err != ESP_OK) {
        s_busy = false;
        return reply(req, "500 Internal Server Error", "{\"error\":\"could not switch to the new firmware\"}");
    }
    esp_app_desc_t desc;
    char out[160] = "{\"ok\":true,\"rebooting\":true}";
    if (esp_ota_get_partition_description(next, &desc) == ESP_OK) {
        snprintf(out, sizeof(out), "{\"ok\":true,\"rebooting\":true,\"slot\":\"%s\",\"version\":\"%.32s\",\"built\":\"%.16s %.16s\"}",
                 next->label, desc.version, desc.date, desc.time);
    }
    ESP_LOGI(TAG, "update written and verified; rebooting into %s", next->label);
    reply(req, "200 OK", out);
    xTaskCreate(restart_task, "ota_restart", 2048, NULL, 5, NULL);
    return ESP_OK;
}

static void confirm_task(void *arg)
{
    (void)arg;
    for (int s = 0; s < CONFIRM_TIMEOUT_S; s++) {
        if (wifi_connected()) {
            vTaskDelay(pdMS_TO_TICKS(5000));  /* still up a few seconds later */
            if (wifi_connected()) {
                esp_ota_mark_app_valid_cancel_rollback();
                ESP_LOGI(TAG, "new firmware confirmed (back on the network)");
                vTaskDelete(NULL);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    ESP_LOGE(TAG, "new firmware did not get on the network in %d s: rolling back", CONFIRM_TIMEOUT_S);
    desk_stop("rollback");
    esp_ota_mark_app_invalid_rollback_and_reboot();
    vTaskDelete(NULL);
}

void ota_confirm_when_online(void)
{
    esp_ota_img_states_t state;
    const esp_partition_t *run = esp_ota_get_running_partition();
    if (esp_ota_get_state_partition(run, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY) {
        ESP_LOGI(TAG, "first boot of new firmware in %s: confirming once on the network", run->label);
        xTaskCreate(confirm_task, "ota_confirm", 3072, NULL, 4, NULL);
    }
}

/* Requests wait in line while an upload runs. After a failed one, stay busy a
 * little longer, so a Go pressed a minute ago is refused and the desk does
 * not start moving when nobody expects it. */
bool ota_busy(void)
{
    return s_busy || (s_ended_ms && now_ms() - s_ended_ms < QUIET_MS);
}

const char *ota_running_slot(void)
{
    const esp_partition_t *run = esp_ota_get_running_partition();
    return run ? run->label : "?";
}

const char *ota_app_version(void)
{
    return esp_app_get_description()->version;
}
