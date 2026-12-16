#include "lights.h"

#include <errno.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lifx.h"
#include "lwip/sockets.h"
#include "nvs.h"
#include "sdkconfig.h"
#include "watch.h"

static const char *TAG = "lights";

#define NVS_NS "baywatch"
#define POLL_MS 5000                 /* LightGet to every known light */
#define RESCAN_MS (60 * 1000)        /* GetService broadcast burst */
/* One broadcast over Wi-Fi reached 5 of ~10 bulbs (measured): send a burst. */
static const int k_burst_ms[] = {0, 500, 1500};
#define BURST_LEN (sizeof(k_burst_ms) / sizeof(k_burst_ms[0]))
#define DARK_LUMA 60                 /* mean luma below this = dark bay */

typedef enum { CMD_SCAN, CMD_POWER, CMD_BRIGHTNESS, CMD_MOTION } cmd_kind_t;

typedef struct {
    cmd_kind_t kind;
    uint8_t target[LIFX_TARGET_SIZE];
    uint8_t value;                   /* on/off, percent, or mean luma */
} cmd_t;

static SemaphoreHandle_t s_lock;     /* guards everything below */
static QueueHandle_t s_cmds;
static lifx_registry_t s_reg;
static lifx_routine_t s_rt;
static lifx_routine_cfg_t s_cfg = {.enabled = false, .only_dark = true,
                                   .dark_luma = DARK_LUMA, .off_after_s = 300};
static uint8_t s_picked[LIFX_MAX_LIGHTS][6];  /* MACs picked for the routine */
static size_t s_picked_count;
static int64_t s_last_scan_ms;
static bool s_running;
static size_t s_burst_next = BURST_LEN;  /* next broadcast of the burst; BURST_LEN = idle */

static int s_sock = -1;
static uint32_t s_source;
static uint8_t s_seq;

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static void lock(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
}

static void unlock(void)
{
    xSemaphoreGive(s_lock);
}

/* ---------------------------------------------------------------- NVS */

static void load_settings(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    uint8_t u8;
    uint16_t u16;
    if (nvs_get_u8(h, "lx_en", &u8) == ESP_OK) {
        s_cfg.enabled = u8;
    }
    if (nvs_get_u8(h, "lx_dark", &u8) == ESP_OK) {
        s_cfg.only_dark = u8;
    }
    if (nvs_get_u16(h, "lx_off", &u16) == ESP_OK) {
        s_cfg.off_after_s = u16;
    }
    size_t len = sizeof(s_picked);
    if (nvs_get_blob(h, "lx_pick", s_picked, &len) == ESP_OK) {
        s_picked_count = len / 6;
    }
    nvs_close(h);
}

static void save_settings(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGE(TAG, "cannot save settings");
        return;
    }
    nvs_set_u8(h, "lx_en", s_cfg.enabled);
    nvs_set_u8(h, "lx_dark", s_cfg.only_dark);
    nvs_set_u16(h, "lx_off", s_cfg.off_after_s);
    nvs_set_blob(h, "lx_pick", s_picked, s_picked_count * 6);
    nvs_commit(h);
    nvs_close(h);
}

static bool is_picked(const uint8_t *target)
{
    for (size_t i = 0; i < s_picked_count; i++) {
        if (memcmp(s_picked[i], target, 6) == 0) {
            return true;
        }
    }
    return false;
}

/* ------------------------------------------------------------ sending */

static void send_to(const uint8_t *pkt, size_t len, uint32_t ip, uint16_t port)
{
    if (len == 0 || s_sock < 0) {
        return;
    }
    struct sockaddr_in to = {
        .sin_family = AF_INET,
        .sin_port = htons(port),
        .sin_addr.s_addr = ip,
    };
    if (sendto(s_sock, pkt, len, 0, (struct sockaddr *)&to, sizeof(to)) < 0) {
        ESP_LOGW(TAG, "sendto failed: errno %d", errno);
    }
}

static void send_broadcast(void)
{
    uint8_t pkt[LIFX_MAX_PACKET];
    const size_t n = lifx_get_service(pkt, sizeof(pkt), s_source, s_seq++);
    send_to(pkt, n, htonl(INADDR_BROADCAST), LIFX_PORT);
}

/* Start a discovery burst (k_burst_ms); scan_step() sends the rest. */
static void send_scan(void)
{
    lock();
    s_last_scan_ms = now_ms();
    unlock();
    s_burst_next = 0;
}

static void scan_step(int64_t now)
{
    if (s_burst_next < BURST_LEN && now - s_last_scan_ms >= k_burst_ms[s_burst_next]) {
        send_broadcast();
        s_burst_next++;
    }
}

/* The caller holds the lock (reads the light). */
static void send_get(const lifx_light_t *l)
{
    uint8_t pkt[LIFX_MAX_PACKET];
    const size_t n = lifx_light_get(pkt, sizeof(pkt), l->target, s_source, s_seq++);
    send_to(pkt, n, l->ip, l->port);
}

static void send_power(lifx_light_t *l, bool on)
{
    uint8_t pkt[LIFX_MAX_PACKET];
    const size_t n = lifx_light_set_power(pkt, sizeof(pkt), l->target, s_source, s_seq++, on,
                                          CONFIG_BAYWATCH_LIFX_FADE_MS);
    send_to(pkt, n, l->ip, l->port);
    l->state.power = on;  /* optimistic; the next LightState confirms */
}

/* ------------------------------------------------------------ receiving */

static void handle_packet(const uint8_t *buf, size_t len, uint32_t from_ip)
{
    lifx_header_t h;
    const uint8_t *payload;
    size_t plen;
    if (!lifx_parse(buf, len, &h, &payload, &plen) || h.source != s_source) {
        return;  /* not LIFX, or an answer to some other app */
    }
    if (h.type == LIFX_STATE_SERVICE) {
        uint8_t service;
        uint32_t port;
        if (!lifx_parse_state_service(payload, plen, &service, &port) ||
            service != LIFX_SERVICE_UDP || port == 0 || port > 0xFFFF) {
            return;
        }
        lock();
        const bool known = lifx_registry_find(&s_reg, h.target) >= 0;
        const int i = lifx_registry_upsert(&s_reg, h.target, from_ip, (uint16_t)port, now_ms());
        if (i >= 0) {
            s_reg.light[i].in_routine = is_picked(h.target);
            send_get(&s_reg.light[i]);
        }
        unlock();
        if (i < 0) {
            ESP_LOGW(TAG, "more than %d LIFX lights: ignoring the rest", LIFX_MAX_LIGHTS);
        } else if (!known) {
            char id[13];
            lifx_target_to_id(h.target, id);
            ESP_LOGI(TAG, "found LIFX light %s", id);
        }
    } else if (h.type == LIFX_LIGHT_STATE) {
        lifx_light_state_t st;
        if (!lifx_parse_light_state(payload, plen, &st)) {
            return;
        }
        lock();
        const int i = lifx_registry_find(&s_reg, h.target);
        if (i >= 0) {
            lifx_light_t *l = &s_reg.light[i];
            if (!l->have_state) {
                ESP_LOGI(TAG, "\"%s\" is %s at %u%%", st.label, st.power ? "on" : "off",
                         lifx_brightness_percent(st.color.brightness));
            }
            l->state = st;
            l->have_state = true;
            l->last_seen_ms = now_ms();
        }
        unlock();
    }
}

/* ------------------------------------------------------------ commands */

static void run_command(const cmd_t *c)
{
    if (c->kind == CMD_SCAN) {
        send_scan();
        return;
    }
    lock();
    if (c->kind == CMD_MOTION) {
        const size_t n = lifx_routine_motion(&s_rt, &s_cfg, &s_reg, now_ms(), c->value);
        for (size_t i = 0; n && i < s_reg.count; i++) {
            lifx_light_t *l = &s_reg.light[i];
            if (l->routine_on && !l->state.power) {
                send_power(l, true);
            }
        }
        unlock();
        if (n) {
            ESP_LOGW(TAG, "movement: switching %u light(s) on (bay luma %u)", (unsigned)n,
                     c->value);
            watch_relearn();  /* our own light change is not an intruder */
        }
        return;
    }
    const int i = lifx_registry_find(&s_reg, c->target);
    if (i >= 0) {
        lifx_light_t *l = &s_reg.light[i];
        l->routine_on = false;  /* the owner takes over this light */
        if (c->kind == CMD_POWER) {
            send_power(l, c->value);
        } else if (c->kind == CMD_BRIGHTNESS) {
            lifx_hsbk_t color = l->state.color;
            color.brightness = lifx_brightness_from_percent(c->value);
            uint8_t pkt[LIFX_MAX_PACKET];
            const size_t n = lifx_light_set_color(pkt, sizeof(pkt), l->target, s_source,
                                                  s_seq++, &color, 300);
            send_to(pkt, n, l->ip, l->port);
            l->state.color = color;
            if (c->value > 0 && !l->state.power) {
                send_power(l, true);
            }
        }
        send_get(l);
    }
    unlock();
}

static void routine_tick(void)
{
    lock();
    const bool off = lifx_routine_tick(&s_rt, &s_cfg, now_ms());
    size_t n = 0;
    if (off) {
        for (size_t i = 0; i < s_reg.count; i++) {
            lifx_light_t *l = &s_reg.light[i];
            if (l->routine_on) {
                send_power(l, false);
                l->routine_on = false;
                n++;
            }
        }
    }
    unlock();
    if (off) {
        ESP_LOGI(TAG, "bay quiet: switched %u light(s) off", (unsigned)n);
        if (n) {
            watch_relearn();
        }
    }
}

/* ------------------------------------------------------------ task */

static void lights_task(void *arg)
{
    (void)arg;
    send_scan();
    int64_t last_poll = now_ms();
    uint8_t buf[LIFX_MAX_PACKET];
    for (;;) {
        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        const int n = recvfrom(s_sock, buf, sizeof(buf), 0, (struct sockaddr *)&from, &from_len);
        if (n > 0) {
            handle_packet(buf, (size_t)n, from.sin_addr.s_addr);
        }
        cmd_t c;
        while (xQueueReceive(s_cmds, &c, 0) == pdTRUE) {
            run_command(&c);
        }
        const int64_t now = now_ms();
        scan_step(now);
        if (now - last_poll >= POLL_MS) {
            last_poll = now;
            lock();
            for (size_t i = 0; i < s_reg.count; i++) {
                send_get(&s_reg.light[i]);
            }
            const bool rescan = now - s_last_scan_ms >= RESCAN_MS;
            unlock();
            if (rescan) {
                send_scan();
            }
        }
        routine_tick();
    }
}

esp_err_t lights_start(void)
{
    s_lock = xSemaphoreCreateMutex();
    s_cmds = xQueueCreate(8, sizeof(cmd_t));
    if (!s_lock || !s_cmds) {
        return ESP_ERR_NO_MEM;
    }
    load_settings();
    s_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s_sock < 0) {
        ESP_LOGE(TAG, "no socket for LIFX (errno %d)", errno);
        return ESP_FAIL;
    }
    const int yes = 1;
    setsockopt(s_sock, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
    const struct timeval tv = {.tv_sec = 0, .tv_usec = 100 * 1000};  /* loop at >= 10 Hz */
    setsockopt(s_sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    const struct sockaddr_in any = {.sin_family = AF_INET, .sin_port = 0,
                                    .sin_addr.s_addr = htonl(INADDR_ANY)};
    if (bind(s_sock, (const struct sockaddr *)&any, sizeof(any)) < 0) {
        ESP_LOGE(TAG, "bind failed (errno %d)", errno);
        close(s_sock);
        s_sock = -1;
        return ESP_FAIL;
    }
    do {
        s_source = esp_random();
    } while (s_source < 2);  /* 0 and 1 mean "broadcast replies" to LIFX */
    s_running = true;
    if (xTaskCreate(lights_task, "lights", 4096, NULL, 3, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "LIFX: discovering lights (routine %s, %u picked)",
             s_cfg.enabled ? "on" : "off", (unsigned)s_picked_count);
    return ESP_OK;
}

/* ------------------------------------------------------------ API */

static bool post(cmd_kind_t kind, const char *id, uint8_t value)
{
    if (!s_running) {
        return false;
    }
    cmd_t c = {.kind = kind, .value = value};
    if (id && !lifx_target_from_id(id, c.target)) {
        return false;
    }
    return xQueueSend(s_cmds, &c, 0) == pdTRUE;
}

void lights_scan(void)
{
    post(CMD_SCAN, NULL, 0);
}

bool lights_set_power(const char *id, bool on)
{
    return post(CMD_POWER, id, on);
}

bool lights_set_brightness(const char *id, uint8_t percent)
{
    return post(CMD_BRIGHTNESS, id, percent > 100 ? 100 : percent);
}

void lights_motion(uint8_t mean_luma)
{
    post(CMD_MOTION, NULL, mean_luma);  /* queue full: drop, the next frame retries */
}

void lights_set_routine(int enabled, int only_dark, int off_after_s)
{
    if (!s_running) {
        return;
    }
    lock();
    if (enabled >= 0) {
        s_cfg.enabled = enabled;
    }
    if (only_dark >= 0) {
        s_cfg.only_dark = only_dark;
    }
    if (off_after_s >= 0) {
        s_cfg.off_after_s = off_after_s > 3600 ? 3600 : (off_after_s < 10 ? 10 : off_after_s);
    }
    save_settings();
    unlock();
}

bool lights_pick(const char *id, bool picked)
{
    uint8_t t[LIFX_TARGET_SIZE];
    if (!s_running || !lifx_target_from_id(id, t)) {
        return false;
    }
    lock();
    size_t j = 0;
    for (size_t i = 0; i < s_picked_count; i++) {  /* drop it, then re-add if picked */
        if (memcmp(s_picked[i], t, 6) != 0) {
            memmove(s_picked[j++], s_picked[i], 6);
        }
    }
    s_picked_count = j;
    if (picked && s_picked_count < LIFX_MAX_LIGHTS) {
        memcpy(s_picked[s_picked_count++], t, 6);
    }
    const int i = lifx_registry_find(&s_reg, t);
    if (i >= 0) {
        s_reg.light[i].in_routine = picked;
    }
    save_settings();
    unlock();
    return true;
}

void lights_snapshot(lights_view_t *out)
{
    memset(out, 0, sizeof(*out));
    if (!s_running) {
        return;
    }
    lock();
    out->running = true;
    out->reg = s_reg;
    out->cfg = s_cfg;
    out->rt = s_rt;
    out->now_ms = now_ms();
    out->last_scan_ms = s_last_scan_ms;
    unlock();
}
