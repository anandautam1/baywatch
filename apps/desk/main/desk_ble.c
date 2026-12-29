/*
 * The desk task: one NimBLE central connection to a Linak desk.
 *
 * Threads:
 *   - NimBLE host task: runs GAP/GATT callbacks. They only copy data and
 *     post events to s_events (or give s_op / s_dpg); they never block.
 *   - desk task (this file): the only caller of GATT procedures. Owns the
 *     connection, runs the move state machine (components/linak).
 *   - HTTP / Matter / display: post to the mailbox or copy s_view.
 *
 * Protocol and setup order follow krzmaz/LinakDeskEsp32Controller and
 * rhyst/linak-controller (both MIT). Our own code.
 */
#include "ota.h"
#include "desk.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "linak.h"
#include "linak_move.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "sdkconfig.h"
#include "settings.h"

static const char *TAG = "desk";

_Static_assert(CONFIG_DESK_MIN_MM < CONFIG_DESK_MAX_MM, "DESK_MIN_MM must be below DESK_MAX_MM");

void ble_store_config_init(void);

#define OP_TIMEOUT_MS 5000
#define DPG_REPLY_MS 1000
#define PAIR_TIMEOUT_MS 30000
#define CONNECT_TIMEOUT_MS 10000
#define SCAN_MS 6000
#define BACKOFF_MIN_MS 1000
#define BACKOFF_MAX_MS 60000

typedef enum {
    EV_WAKE,          /* mailbox has something */
    EV_SYNC,          /* NimBLE host ready */
    EV_CONNECTED,
    EV_DISCONNECTED,
    EV_ENC,
    EV_HEIGHT,
    EV_SCAN,          /* start a scan */
    EV_SCAN_DONE,
    EV_CHOOSE,        /* settings changed: reconnect to the chosen desk */
} ev_kind_t;

typedef struct {
    ev_kind_t kind;
    int status;
    uint16_t conn;
    uint16_t raw;
    int16_t speed;
} ev_t;

/* ------------------------------------------------------------ shared state */

static SemaphoreHandle_t s_lock;   /* s_view, s_found, s_mb, s_set */
static QueueHandle_t s_events;
static desk_view_t s_view;
static desk_found_t s_found[DESK_MAX_FOUND];
static int s_found_n;
static linak_mailbox_t s_mb;
static desk_settings_t s_set;

/* desk task only */
static linak_move_t s_move;
static linak_move_cfg_t s_cfg;
static uint8_t s_own_addr_type;
static bool s_synced;
static uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_base_01mm;
static uint32_t s_backoff_ms = BACKOFF_MIN_MS;
static uint32_t s_next_try_ms;
static uint32_t s_deadline_ms;     /* connect / pairing timeout */

static struct {
    uint16_t control, dpg, output, input;    /* value handles */
    uint16_t dpg_cccd, output_cccd;
} s_h;

static void lock(void) { xSemaphoreTake(s_lock, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGive(s_lock); }

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static bool due(uint32_t now, uint32_t t)
{
    return (int32_t)(now - t) >= 0;
}

static void post(const ev_t *e)
{
    if (xQueueSend(s_events, e, 0) != pdTRUE) {
        ESP_LOGW(TAG, "event queue full, dropped event %d", e->kind);
    }
}

static void post_kind(ev_kind_t k)
{
    const ev_t e = {.kind = k};
    post(&e);
}

static void addr_to_str(const uint8_t a[6], char out[18])
{
    snprintf(out, 18, "%02x:%02x:%02x:%02x:%02x:%02x", a[5], a[4], a[3], a[2], a[1], a[0]);
}

static bool str_to_addr(const char *s, uint8_t a[6])
{
    unsigned v[6];
    if (sscanf(s, "%2x:%2x:%2x:%2x:%2x:%2x", &v[5], &v[4], &v[3], &v[2], &v[1], &v[0]) != 6) {
        return false;
    }
    for (int i = 0; i < 6; i++) {
        a[i] = (uint8_t)v[i];
    }
    return true;
}

static void set_link(desk_link_t l)
{
    lock();
    s_view.link = l;
    if (l != DESK_LINK_READY) {
        s_view.have_height = false;  /* never report a stale height */
        s_view.moving = false;
    }
    unlock();
}

static void set_error(const char *msg)
{
    lock();
    strlcpy(s_view.last_error, msg, sizeof(s_view.last_error));
    unlock();
    if (msg[0]) {
        ESP_LOGW(TAG, "%s", msg);
    }
}

const char *desk_link_name(desk_link_t l)
{
    switch (l) {
    case DESK_LINK_NONE: return "no_desk";
    case DESK_LINK_WAIT: return "disconnected";
    case DESK_LINK_CONNECTING: return "connecting";
    case DESK_LINK_PAIRING: return "pairing";
    case DESK_LINK_SETUP: return "setup";
    case DESK_LINK_READY: return "connected";
    }
    return "unknown";
}

/* ------------------------------------------------------------ limits */

static int32_t preset_or(int32_t v, int32_t dflt)
{
    return linak_clamp_mm(v ? v : dflt, CONFIG_DESK_MIN_MM, CONFIG_DESK_MAX_MM);
}

/* Recompute limits in raw units after the base height is known. */
static void apply_base(uint16_t base_01mm, const char *source)
{
    s_base_01mm = base_01mm;
    s_cfg.min_raw = linak_mm_to_raw(CONFIG_DESK_MIN_MM, base_01mm);
    s_cfg.max_raw = linak_mm_to_raw(CONFIG_DESK_MAX_MM, base_01mm);
    lock();
    s_view.base_mm = (base_01mm + 5) / 10;
    s_view.base_source = source;
    unlock();
    ESP_LOGI(TAG, "base height %d mm (%s); limits %d..%d mm = raw %u..%u",
             (int)((base_01mm + 5) / 10), source, CONFIG_DESK_MIN_MM, CONFIG_DESK_MAX_MM,
             s_cfg.min_raw, s_cfg.max_raw);
}

/* ------------------------------------------------------------ GATT, sync */

/* One GATT procedure at a time, from the desk task only. A sequence number
 * in the callback argument keeps a late callback (after a timeout) from
 * completing the next procedure. */
static struct {
    SemaphoreHandle_t done;
    uint32_t seq;
    int status;
    bool found;
    uint16_t start, end;           /* service range */
    uint16_t val;                  /* characteristic value handle */
    uint16_t cccd;
    uint8_t buf[LINAK_DPG_MAX];
    uint16_t len;
} s_op;

static SemaphoreHandle_t s_dpg_done;
static uint8_t s_dpg_buf[LINAK_DPG_MAX];
static uint16_t s_dpg_len;

#define OP_ARG ((void *)(uintptr_t)s_op.seq)
#define OP_STALE(arg) ((uint32_t)(uintptr_t)(arg) != s_op.seq)

static void op_begin(void)
{
    s_op.seq++;
    s_op.status = 0;
    s_op.found = false;
    xSemaphoreTake(s_op.done, 0);
}

static int op_end(int rc)
{
    if (rc != 0) {
        return rc;
    }
    if (xSemaphoreTake(s_op.done, pdMS_TO_TICKS(OP_TIMEOUT_MS)) != pdTRUE) {
        s_op.seq++;  /* ignore the callback if it still comes */
        return BLE_HS_ETIMEOUT;
    }
    return s_op.status;
}

static void op_finish(int status)
{
    s_op.status = status;
    xSemaphoreGive(s_op.done);
}

static int svc_cb(uint16_t conn, const struct ble_gatt_error *err, const struct ble_gatt_svc *svc,
                  void *arg)
{
    (void)conn;
    if (OP_STALE(arg)) {
        return 0;
    }
    if (err->status == 0 && svc) {
        s_op.start = svc->start_handle;
        s_op.end = svc->end_handle;
        s_op.found = true;
    } else if (err->status == BLE_HS_EDONE) {
        op_finish(s_op.found ? 0 : BLE_HS_ENOENT);
    } else {
        op_finish(err->status);
    }
    return 0;
}

static int chr_cb(uint16_t conn, const struct ble_gatt_error *err, const struct ble_gatt_chr *chr,
                  void *arg)
{
    (void)conn;
    if (OP_STALE(arg)) {
        return 0;
    }
    if (err->status == 0 && chr) {
        if (!s_op.found) {
            s_op.val = chr->val_handle;
            s_op.found = true;
        }
    } else if (err->status == BLE_HS_EDONE) {
        op_finish(s_op.found ? 0 : BLE_HS_ENOENT);
    } else {
        op_finish(err->status);
    }
    return 0;
}

static int dsc_cb(uint16_t conn, const struct ble_gatt_error *err, uint16_t chr_val,
                  const struct ble_gatt_dsc *dsc, void *arg)
{
    (void)conn;
    (void)chr_val;
    if (OP_STALE(arg)) {
        return 0;
    }
    if (err->status == 0 && dsc) {
        /* Stop at the next characteristic declaration. */
        if (ble_uuid_cmp(&dsc->uuid.u, BLE_UUID16_DECLARE(BLE_ATT_UUID_CHARACTERISTIC)) == 0) {
            s_op.end = 0;
        } else if (s_op.end && !s_op.found &&
                   ble_uuid_cmp(&dsc->uuid.u, BLE_UUID16_DECLARE(BLE_GATT_DSC_CLT_CFG_UUID16)) == 0) {
            s_op.cccd = dsc->handle;
            s_op.found = true;
        }
    } else if (err->status == BLE_HS_EDONE) {
        op_finish(s_op.found ? 0 : BLE_HS_ENOENT);
    } else {
        op_finish(err->status);
    }
    return 0;
}

static int attr_cb(uint16_t conn, const struct ble_gatt_error *err, struct ble_gatt_attr *attr,
                   void *arg)
{
    (void)conn;
    if (OP_STALE(arg)) {
        return 0;
    }
    if (err->status == 0 && attr && attr->om) {
        uint16_t n = OS_MBUF_PKTLEN(attr->om);
        if (n > sizeof(s_op.buf)) {
            n = sizeof(s_op.buf);
        }
        os_mbuf_copydata(attr->om, 0, n, s_op.buf);
        s_op.len = n;
    }
    op_finish(err->status);
    return 0;
}

static void make_uuid(uint16_t xxxx, ble_uuid128_t *u)
{
    u->u.type = BLE_UUID_TYPE_128;
    linak_uuid128(xxxx, u->value);
}

/* Find characteristic chr_id in service svc_id; optionally its CCCD. */
static int find_chr(uint16_t svc_id, uint16_t chr_id, uint16_t *val, uint16_t *cccd)
{
    ble_uuid128_t su, cu;
    make_uuid(svc_id, &su);
    make_uuid(chr_id, &cu);
    op_begin();
    int rc = op_end(ble_gattc_disc_svc_by_uuid(s_conn, &su.u, svc_cb, OP_ARG));
    if (rc) {
        ESP_LOGE(TAG, "service 99fa%04x not found (%d)", svc_id, rc);
        return rc;
    }
    const uint16_t start = s_op.start, end = s_op.end;
    op_begin();
    rc = op_end(ble_gattc_disc_chrs_by_uuid(s_conn, start, end, &cu.u, chr_cb, OP_ARG));
    if (rc) {
        ESP_LOGE(TAG, "characteristic 99fa%04x not found (%d)", chr_id, rc);
        return rc;
    }
    *val = s_op.val;
    if (!cccd) {
        return 0;
    }
    if (*val >= end) {
        return BLE_HS_ENOENT;
    }
    op_begin();
    s_op.end = end;  /* non-zero until the next characteristic declaration */
    rc = op_end(ble_gattc_disc_all_dscs(s_conn, *val, end, dsc_cb, OP_ARG));
    if (rc) {
        ESP_LOGE(TAG, "no notifications on 99fa%04x (%d)", chr_id, rc);
        return rc;
    }
    *cccd = s_op.cccd;
    return 0;
}

static int gatt_write(uint16_t handle, const uint8_t *data, size_t len)
{
    op_begin();
    return op_end(ble_gattc_write_flat(s_conn, handle, data, (uint16_t)len, attr_cb, OP_ARG));
}

static int gatt_read(uint16_t handle)
{
    op_begin();
    s_op.len = 0;
    return op_end(ble_gattc_read(s_conn, handle, attr_cb, OP_ARG));
}

static int subscribe(uint16_t cccd)
{
    const uint8_t on[2] = {0x01, 0x00};
    return gatt_write(cccd, on, sizeof(on));
}

/* DPG command: write, then wait for the reply notification. If none comes,
 * read the characteristic (krzmaz reads; rhyst waits for the notification). */
static int dpg_command(const uint8_t *req, size_t req_len, uint8_t *reply, size_t cap)
{
    xSemaphoreTake(s_dpg_done, 0);
    int rc = gatt_write(s_h.dpg, req, req_len);
    if (rc) {
        return -1;
    }
    if (xSemaphoreTake(s_dpg_done, pdMS_TO_TICKS(DPG_REPLY_MS)) == pdTRUE) {
        const size_t n = s_dpg_len < cap ? s_dpg_len : cap;
        memcpy(reply, s_dpg_buf, n);
        return (int)n;
    }
    if (gatt_read(s_h.dpg) != 0) {
        return -1;
    }
    const size_t n = s_op.len < cap ? s_op.len : cap;
    memcpy(reply, s_op.buf, n);
    return (int)n;
}

/* ------------------------------------------------------------ desk commands */

static int write_control(uint8_t cmd)
{
    uint8_t b[2];
    linak_control_cmd(cmd, b);
    return gatt_write(s_h.control, b, sizeof(b));
}

static int write_input(uint16_t v)
{
    uint8_t b[2];
    linak_encode_u16(v, b);
    return gatt_write(s_h.input, b, sizeof(b));
}

static void send_stop(void)
{
    /* Both writes, even if the first fails. */
    const int a = write_control(LINAK_CMD_STOP);
    const int b = write_input(LINAK_INPUT_STOP);
    if (a || b) {
        ESP_LOGE(TAG, "stop write failed (%d, %d)", a, b);
    }
}

static void publish_move(void)
{
    lock();
    s_view.moving = s_move.running;
    s_view.target_mm = s_move.running ? linak_raw_to_mm(s_move.target_raw, s_base_01mm) : 0;
    s_view.last_stop = s_move.last_stop;
    unlock();
}

static void do_action(linak_action_t a)
{
    int rc = 0;
    switch (a) {
    case LINAK_ACT_NONE:
        break;
    case LINAK_ACT_START:
        /* wake, stop, then the target (rhyst/linak-controller move_to) */
        rc = write_control(LINAK_CMD_WAKE);
        if (!rc) {
            rc = write_control(LINAK_CMD_STOP);
        }
        if (!rc) {
            rc = write_input(s_move.target_raw);
        }
        break;
    case LINAK_ACT_SEND_TARGET:
        rc = write_input(s_move.target_raw);
        break;
    case LINAK_ACT_STOP:
        send_stop();
        ESP_LOGI(TAG, "%s: %s at %d mm", s_move.running ? "stop before the new target" : "move ended",
                 linak_stop_reason_name(s_move.last_stop),
                 (int)linak_raw_to_mm(s_move.last_raw, s_base_01mm));
        break;
    }
    if (rc) {
        /* A failed write while moving: stop rather than guess. */
        ESP_LOGE(TAG, "desk write failed (%d): stopping", rc);
        linak_move_stop(&s_move, now_ms());
        send_stop();
    }
    publish_move();
}

static void handle_mailbox(void)
{
    for (;;) {
        int32_t target_mm = 0;
        lock();
        const linak_mb_kind_t k = linak_mailbox_take(&s_mb, &target_mm);
        const bool ready = s_view.link == DESK_LINK_READY;
        const bool have = s_view.have_height;
        unlock();
        if (k == LINAK_MB_NONE) {
            return;
        }
        if (!ready) {
            continue;  /* nothing ever waits for a connection */
        }
        if (k == LINAK_MB_STOP) {
            do_action(linak_move_stop(&s_move, now_ms()));
            continue;
        }
        const int32_t mm = linak_clamp_mm(target_mm, CONFIG_DESK_MIN_MM, CONFIG_DESK_MAX_MM);
        const linak_action_t a = linak_move_start(&s_move, &s_cfg, linak_mm_to_raw(mm, s_base_01mm),
                                                  have, s_move.last_raw, now_ms());
        if (s_move.running) {
            ESP_LOGI(TAG, "moving to %d mm (from %d mm)", (int)mm,
                     (int)linak_raw_to_mm(s_move.last_raw, s_base_01mm));
        }
        do_action(a);
    }
}

/* ------------------------------------------------------------ GAP */

static void scan_record(const struct ble_gap_disc_desc *d)
{
    struct ble_hs_adv_fields f;
    if (ble_hs_adv_parse_fields(&f, d->data, d->length_data) != 0) {
        return;
    }
    ble_uuid128_t ctl;
    make_uuid(LINAK_UUID_CONTROL_SVC, &ctl);
    bool by_uuid = false;
    for (int i = 0; i < f.num_uuids128; i++) {
        if (ble_uuid_cmp(&f.uuids128[i].u, &ctl.u) == 0) {
            by_uuid = true;
        }
    }
    char name[32] = "";
    if (f.name && f.name_len) {
        const size_t n = f.name_len < sizeof(name) - 1 ? f.name_len : sizeof(name) - 1;
        memcpy(name, f.name, n);
        name[n] = '\0';
    }
    /* IKEA IDASEN and other Linak desks name themselves "Desk XXXX". */
    const bool by_name = strncmp(name, "Desk", 4) == 0;
    char addr[18];
    addr_to_str(d->addr.val, addr);

    lock();
    int i = 0;
    while (i < s_found_n && strcmp(s_found[i].addr, addr) != 0) {
        i++;
    }
    if (i == s_found_n) {
        if (!(by_uuid || by_name) || s_found_n == DESK_MAX_FOUND) {
            unlock();
            return;
        }
        s_found_n++;
        memset(&s_found[i], 0, sizeof(s_found[i]));
        strlcpy(s_found[i].addr, addr, sizeof(s_found[i].addr));
    }
    s_found[i].addr_type = d->addr.type;
    s_found[i].rssi = d->rssi;
    s_found[i].by_uuid |= by_uuid;
    if (name[0]) {
        strlcpy(s_found[i].name, name, sizeof(s_found[i].name));
    }
    unlock();
}

static int gap_cb(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    ev_t e = {0};
    switch (event->type) {
    case BLE_GAP_EVENT_DISC:
        scan_record(&event->disc);
        return 0;
    case BLE_GAP_EVENT_DISC_COMPLETE:
        post_kind(EV_SCAN_DONE);
        return 0;
    case BLE_GAP_EVENT_CONNECT:
        e.kind = EV_CONNECTED;
        e.status = event->connect.status;
        e.conn = event->connect.conn_handle;
        post(&e);
        return 0;
    case BLE_GAP_EVENT_DISCONNECT:
        e.kind = EV_DISCONNECTED;
        e.status = event->disconnect.reason;
        e.conn = event->disconnect.conn.conn_handle;
        post(&e);
        return 0;
    case BLE_GAP_EVENT_ENC_CHANGE:
        e.kind = EV_ENC;
        e.status = event->enc_change.status;
        e.conn = event->enc_change.conn_handle;
        post(&e);
        return 0;
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        /* The desk lost our bond (or was paired again): forget ours, retry. */
        struct ble_gap_conn_desc desc;
        if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc) == 0) {
            ble_store_util_delete_peer(&desc.peer_id_addr);
        }
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }
    case BLE_GAP_EVENT_NOTIFY_RX: {
        const uint16_t h = event->notify_rx.attr_handle;
        uint8_t buf[LINAK_DPG_MAX];
        uint16_t n = OS_MBUF_PKTLEN(event->notify_rx.om);
        if (n > sizeof(buf)) {
            n = sizeof(buf);
        }
        os_mbuf_copydata(event->notify_rx.om, 0, n, buf);
        if (h == s_h.output && h) {
            if (linak_decode_height_speed(buf, n, &e.raw, &e.speed)) {
                e.kind = EV_HEIGHT;
                post(&e);
            }
        } else if (h == s_h.dpg && h) {
            memcpy(s_dpg_buf, buf, n);
            s_dpg_len = n;
            xSemaphoreGive(s_dpg_done);
        }
        return 0;
    }
    case BLE_GAP_EVENT_MTU:
        return 0;
    default:
        return 0;
    }
}

static void on_sync(void)
{
    if (ble_hs_util_ensure_addr(0) != 0 || ble_hs_id_infer_auto(0, &s_own_addr_type) != 0) {
        ESP_LOGE(TAG, "no Bluetooth address");
        return;
    }
    post_kind(EV_SYNC);
}

static void on_reset(int reason)
{
    ESP_LOGE(TAG, "NimBLE host reset (%d)", reason);
}

static void host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

/* ------------------------------------------------------------ connection */

static void schedule_retry(void)
{
    s_next_try_ms = now_ms() + s_backoff_ms;
    ESP_LOGI(TAG, "reconnecting in %u s", (unsigned)(s_backoff_ms / 1000));
    s_backoff_ms = s_backoff_ms * 2 > BACKOFF_MAX_MS ? BACKOFF_MAX_MS : s_backoff_ms * 2;
    set_link(DESK_LINK_WAIT);
}

static void try_connect(void)
{
    lock();
    const desk_settings_t set = s_set;
    const bool scanning = s_view.scanning;
    unlock();
    if (!set.chosen || scanning || !s_synced) {
        return;
    }
    ble_addr_t peer = {.type = set.addr_type};
    memcpy(peer.val, set.addr, 6);
    struct ble_gap_conn_params params = {
        .scan_itvl = 0x0010, .scan_window = 0x0010,
        .itvl_min = BLE_GAP_INITIAL_CONN_ITVL_MIN, .itvl_max = BLE_GAP_INITIAL_CONN_ITVL_MAX,
        .latency = 0, .supervision_timeout = 0x0100,  /* 2.56 s */
        .min_ce_len = 0, .max_ce_len = 0,
    };
    const int rc = ble_gap_connect(s_own_addr_type, &peer, CONNECT_TIMEOUT_MS, &params, gap_cb, NULL);
    if (rc) {
        ESP_LOGW(TAG, "connect failed to start (%d)", rc);
        schedule_retry();
        return;
    }
    char a[18];
    addr_to_str(set.addr, a);
    ESP_LOGI(TAG, "connecting to %s (%s)", a, set.addr_type ? "random" : "public");
    s_deadline_ms = now_ms() + CONNECT_TIMEOUT_MS + 2000;
    set_link(DESK_LINK_CONNECTING);
}

static void drop_link(const char *why)
{
    if (why) {
        set_error(why);
    }
    if (s_conn != BLE_HS_CONN_HANDLE_NONE) {
        ble_gap_terminate(s_conn, BLE_ERR_REM_USER_CONN_TERM);
        /* EV_DISCONNECTED follows and schedules the retry. */
    } else {
        schedule_retry();
    }
}

static int setup_desk(void)
{
    memset(&s_h, 0, sizeof(s_h));
    uint16_t control = 0, dpg = 0, output = 0, input = 0, dpg_cccd = 0, out_cccd = 0;
    int rc = find_chr(LINAK_UUID_CONTROL_SVC, LINAK_UUID_CONTROL_CHR, &control, NULL);
    if (!rc) rc = find_chr(LINAK_UUID_DPG_SVC, LINAK_UUID_DPG_CHR, &dpg, &dpg_cccd);
    if (!rc) rc = find_chr(LINAK_UUID_OUTPUT_SVC, LINAK_UUID_OUTPUT_CHR, &output, &out_cccd);
    if (!rc) rc = find_chr(LINAK_UUID_INPUT_SVC, LINAK_UUID_INPUT_CHR, &input, NULL);
    if (rc) {
        return rc;
    }
    s_h.control = control;
    s_h.input = input;
    s_h.dpg = dpg;
    s_h.dpg_cccd = dpg_cccd;
    rc = subscribe(dpg_cccd);
    if (rc) {
        ESP_LOGE(TAG, "DPG subscribe failed (%d)", rc);
        return rc;
    }

    /* User ID: the DPG1C panel needs its first byte to be 1. */
    uint8_t req[LINAK_DPG_MAX], reply[LINAK_DPG_MAX];
    int n = dpg_command(req, linak_dpg_read(LINAK_DPG_USER_ID, req), reply, sizeof(reply));
    if (n > 0) {
        const size_t w = linak_user_id_fix(reply, (size_t)n, req, sizeof(req));
        if (w) {
            ESP_LOGI(TAG, "setting user ID byte 0 to 1 (DPG1C)");
            dpg_command(req, w, reply, sizeof(reply));
        }
    } else {
        ESP_LOGW(TAG, "no user ID reply");
    }

    /* Base height: NVS calibration, then Kconfig, then the desk, then fallback. */
    lock();
    const uint16_t nvs_base = s_set.base_01mm;
    unlock();
    if (nvs_base) {
        apply_base(nvs_base, "nvs");
    } else if (CONFIG_DESK_BASE_MM > 0) {
        apply_base((uint16_t)(CONFIG_DESK_BASE_MM * 10), "kconfig");
    } else {
        uint16_t base = 0;
        n = dpg_command(req, linak_dpg_read(LINAK_DPG_BASE_OFFSET, req), reply, sizeof(reply));
        if (n > 0 && linak_parse_base(reply, (size_t)n, &base) && base > 0) {
            apply_base(base, "desk");
        } else {
            ESP_LOGW(TAG, "desk did not report its base height; using %d mm",
                     CONFIG_DESK_FALLBACK_BASE_MM);
            apply_base((uint16_t)(CONFIG_DESK_FALLBACK_BASE_MM * 10), "fallback");
        }
    }

    /* Height notifications, then one read for the current height. */
    s_h.output = output;
    s_h.output_cccd = out_cccd;
    rc = subscribe(out_cccd);
    if (rc) {
        ESP_LOGE(TAG, "height subscribe failed (%d)", rc);
        return rc;
    }
    rc = gatt_read(output);
    uint16_t raw;
    int16_t speed;
    if (rc || !linak_decode_height_speed(s_op.buf, s_op.len, &raw, &speed)) {
        ESP_LOGE(TAG, "height read failed (%d)", rc);
        return rc ? rc : BLE_HS_EBADDATA;
    }
    linak_move_on_height(&s_move, &s_cfg, raw, speed, now_ms());  /* not running: report only */
    lock();
    s_view.raw = raw;
    s_view.speed = speed;
    s_view.height_mm = linak_raw_to_mm(raw, s_base_01mm);
    s_view.have_height = true;
    s_view.link = DESK_LINK_READY;
    s_view.last_error[0] = '\0';
    unlock();
    ESP_LOGI(TAG, "desk ready at %d mm", (int)linak_raw_to_mm(raw, s_base_01mm));
    return 0;
}

static void start_scan(void)
{
    if (!s_synced) {
        return;
    }
    if (s_view.link == DESK_LINK_CONNECTING) {
        ble_gap_conn_cancel();
        set_link(DESK_LINK_WAIT);
    }
    struct ble_gap_disc_params p = {
        .itvl = 0, .window = 0, .filter_policy = 0,
        .limited = 0, .passive = 0, .filter_duplicates = 1,
    };
    lock();
    s_found_n = 0;
    unlock();
    const int rc = ble_gap_disc(s_own_addr_type, SCAN_MS, &p, gap_cb, NULL);
    if (rc) {
        ESP_LOGW(TAG, "scan failed to start (%d)", rc);
        return;
    }
    lock();
    s_view.scanning = true;
    unlock();
    ESP_LOGI(TAG, "scanning for desks (%d s)", SCAN_MS / 1000);
}

static void handle_event(const ev_t *e)
{
    switch (e->kind) {
    case EV_WAKE:
        break;
    case EV_SYNC:
        s_synced = true;
        lock();
        const bool chosen = s_set.chosen;
        unlock();
        if (chosen) {
            s_next_try_ms = now_ms();
            set_link(DESK_LINK_WAIT);
        } else {
            set_link(DESK_LINK_NONE);
            start_scan();
        }
        break;
    case EV_CONNECTED:
        if (e->status != 0) {
            set_error("desk not reachable (out of range or off?)");
            schedule_retry();
            break;
        }
        s_conn = e->conn;
        set_link(DESK_LINK_PAIRING);
        s_deadline_ms = now_ms() + PAIR_TIMEOUT_MS;
        {
            const int rc = ble_gap_security_initiate(s_conn);
            if (rc && rc != BLE_HS_EALREADY) {
                ESP_LOGW(TAG, "security failed to start (%d)", rc);
                drop_link("pairing failed to start");
            }
        }
        break;
    case EV_ENC:
        if (e->conn != s_conn) {
            break;
        }
        if (e->status != 0) {
            /* Stale bond on our side, or the desk is not in pairing mode. */
            struct ble_gap_conn_desc desc;
            if (ble_gap_conn_find(s_conn, &desc) == 0) {
                ble_store_util_delete_peer(&desc.peer_id_addr);
            }
            drop_link("pairing failed: press the pairing button on the desk");
            break;
        }
        set_link(DESK_LINK_SETUP);
        if (setup_desk() != 0) {
            drop_link("desk setup failed (not a Linak desk?)");
        } else {
            s_backoff_ms = BACKOFF_MIN_MS;
        }
        break;
    case EV_DISCONNECTED:
        if (e->conn != s_conn && s_conn != BLE_HS_CONN_HANDLE_NONE) {
            break;
        }
        if (s_move.running) {
            ESP_LOGW(TAG, "link lost during a move: move abandoned (the desk stops by itself)");
        }
        linak_move_disconnected(&s_move);
        memset(&s_h, 0, sizeof(s_h));
        s_conn = BLE_HS_CONN_HANDLE_NONE;
        lock();
        s_mb = (linak_mailbox_t){0};  /* nothing queued survives a disconnect */
        const bool still_chosen = s_set.chosen;
        unlock();
        publish_move();
        ESP_LOGW(TAG, "desk disconnected (reason 0x%x)", e->status);
        if (still_chosen) {
            schedule_retry();
        } else {
            set_link(DESK_LINK_NONE);
        }
        break;
    case EV_HEIGHT: {
        const linak_action_t a = linak_move_on_height(&s_move, &s_cfg, e->raw, e->speed, now_ms());
        lock();
        if (s_view.link == DESK_LINK_READY) {
            s_view.raw = e->raw;
            s_view.speed = e->speed;
            s_view.height_mm = linak_raw_to_mm(e->raw, s_base_01mm);
            s_view.have_height = true;
        }
        unlock();
        do_action(a);
        break;
    }
    case EV_SCAN:
        start_scan();
        break;
    case EV_SCAN_DONE:
        lock();
        s_view.scanning = false;
        const int n = s_found_n;
        unlock();
        ESP_LOGI(TAG, "scan done: %d desk(s) found", n);
        s_next_try_ms = now_ms();
        break;
    case EV_CHOOSE:
        s_backoff_ms = BACKOFF_MIN_MS;
        s_next_try_ms = now_ms();
        if (s_conn != BLE_HS_CONN_HANDLE_NONE) {
            drop_link(NULL);
        } else if (s_view.link == DESK_LINK_CONNECTING) {
            ble_gap_conn_cancel();
        }
        lock();
        const bool c = s_set.chosen;
        unlock();
        set_link(c ? DESK_LINK_WAIT : DESK_LINK_NONE);
        break;
    }
}

static void desk_task(void *arg)
{
    (void)arg;
    for (;;) {
        ev_t e;
        const TickType_t wait = pdMS_TO_TICKS(s_move.running ? 50 : 250);
        if (xQueueReceive(s_events, &e, wait) == pdTRUE) {
            handle_event(&e);
        }
        handle_mailbox();
        if (s_move.running) {
            do_action(linak_move_tick(&s_move, &s_cfg, now_ms()));
        }
        const uint32_t now = now_ms();
        lock();
        const desk_link_t link = s_view.link;
        unlock();
        if (link == DESK_LINK_WAIT && due(now, s_next_try_ms)) {
            try_connect();
        } else if ((link == DESK_LINK_CONNECTING || link == DESK_LINK_PAIRING) &&
                   due(now, s_deadline_ms)) {
            if (link == DESK_LINK_CONNECTING) {
                ble_gap_conn_cancel();
                set_error("desk not reachable (out of range or off?)");
                schedule_retry();
            } else {
                drop_link("pairing timed out: press the pairing button on the desk");
            }
        }
    }
}

/* ------------------------------------------------------------ public */

esp_err_t desk_start(void)
{
    s_lock = xSemaphoreCreateMutex();
    s_events = xQueueCreate(16, sizeof(ev_t));
    s_op.done = xSemaphoreCreateBinary();
    s_dpg_done = xSemaphoreCreateBinary();
    if (!s_lock || !s_events || !s_op.done || !s_dpg_done) {
        return ESP_ERR_NO_MEM;
    }
    settings_load(&s_set);
    linak_move_init(&s_move);
    linak_move_cfg_default(&s_cfg);
    s_cfg.move_timeout_ms = CONFIG_DESK_MOVE_TIMEOUT_S * 1000;
    s_cfg.resend_ms = CONFIG_DESK_RESEND_MS;

    s_view.link = DESK_LINK_NONE;
    s_view.chosen = s_set.chosen;
    s_view.min_mm = CONFIG_DESK_MIN_MM;
    s_view.max_mm = CONFIG_DESK_MAX_MM;
    s_view.sit_mm = preset_or(s_set.sit_mm, CONFIG_DESK_SIT_MM);
    s_view.stand_mm = preset_or(s_set.stand_mm, CONFIG_DESK_STAND_MM);
    s_view.base_source = "unknown";
    if (s_set.chosen) {
        addr_to_str(s_set.addr, s_view.addr);
        strlcpy(s_view.name, s_set.name, sizeof(s_view.name));
    }

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NimBLE init failed: %s", esp_err_to_name(err));
        return err;
    }
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    /* Bond with the desk. No display or keyboard: Just Works pairing, made
     * possible by the pairing button on the desk. */
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_store_config_init();  /* bonds in NVS (CONFIG_BT_NIMBLE_NVS_PERSIST) */

    if (xTaskCreate(desk_task, "desk", 4096, NULL, 6, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    nimble_port_freertos_init(host_task);
    return ESP_OK;
}

void desk_view(desk_view_t *out)
{
    lock();
    *out = s_view;
    unlock();
}

int desk_found(desk_found_t *out, int max)
{
    lock();
    const int n = s_found_n < max ? s_found_n : max;
    memcpy(out, s_found, (size_t)n * sizeof(*out));
    unlock();
    return n;
}

bool desk_move_mm(int32_t mm, const char *who)
{
#if CONFIG_DESK_OTA
    if (ota_busy()) {
        ESP_LOGW(TAG, "move refused: firmware update in progress");
        return false;
    }
#endif
    lock();
    const bool ready = s_view.link == DESK_LINK_READY && s_view.have_height;
    if (ready) {
        linak_mailbox_post_target(&s_mb, mm);
    }
    unlock();
    if (!ready) {
        return false;
    }
    ESP_LOGI(TAG, "%s asked for %d mm", who, (int)mm);
    post_kind(EV_WAKE);
    return true;
}

void desk_stop(const char *who)
{
    lock();
    linak_mailbox_post_stop(&s_mb);
    unlock();
    ESP_LOGI(TAG, "%s asked to stop", who);
    const ev_t e = {.kind = EV_WAKE};
    /* Front of the queue: stop is handled before anything waiting. */
    xQueueSendToFront(s_events, &e, 0);
}

void desk_scan(void)
{
    post_kind(EV_SCAN);
}

bool desk_choose(const char *addr)
{
    lock();
    if (!addr[0]) {
        s_set.chosen = false;
        s_set.name[0] = '\0';
        s_view.chosen = false;
        s_view.addr[0] = s_view.name[0] = '\0';
    } else {
        int i = 0;
        while (i < s_found_n && strcasecmp(s_found[i].addr, addr) != 0) {
            i++;
        }
        if (i == s_found_n || !str_to_addr(s_found[i].addr, s_set.addr)) {
            unlock();
            return false;  /* only desks from the last scan (we need the address type) */
        }
        s_set.chosen = true;
        s_set.addr_type = s_found[i].addr_type;
        strlcpy(s_set.name, s_found[i].name, sizeof(s_set.name));
        s_view.chosen = true;
        strlcpy(s_view.addr, s_found[i].addr, sizeof(s_view.addr));
        strlcpy(s_view.name, s_found[i].name, sizeof(s_view.name));
    }
    const desk_settings_t copy = s_set;
    unlock();
    settings_save(&copy);
    post_kind(EV_CHOOSE);
    return true;
}

bool desk_save_preset(const char *which)
{
    lock();
    if (!s_view.have_height) {
        unlock();
        return false;
    }
    const int32_t mm = linak_clamp_mm(s_view.height_mm, CONFIG_DESK_MIN_MM, CONFIG_DESK_MAX_MM);
    if (strcmp(which, "sit") == 0) {
        s_set.sit_mm = s_view.sit_mm = mm;
    } else if (strcmp(which, "stand") == 0) {
        s_set.stand_mm = s_view.stand_mm = mm;
    } else {
        unlock();
        return false;
    }
    const desk_settings_t copy = s_set;
    unlock();
    settings_save(&copy);
    ESP_LOGI(TAG, "preset %s = %d mm", which, (int)mm);
    return true;
}

bool desk_calibrate(int32_t mm)
{
    lock();
    if (s_view.moving) {
        unlock();
        return false;  /* calibrating reconnects: never in the middle of a move */
    }
    if (mm == 0) {
        s_set.base_01mm = 0;
    } else {
        if (!s_view.have_height || mm < 300 || mm > 2000) {
            unlock();
            return false;
        }
        const int32_t base = mm * 10 - s_view.raw;
        if (base <= 0 || base > 0xffff) {
            unlock();
            return false;
        }
        s_set.base_01mm = (uint16_t)base;
    }
    const desk_settings_t copy = s_set;
    unlock();
    settings_save(&copy);
    ESP_LOGI(TAG, "calibration %s; applies at the next connection",
             mm ? "saved" : "cleared");
    /* Reconnect so the new base is applied in one place (setup_desk). */
    post_kind(EV_CHOOSE);
    return true;
}
