#include "linak_move.h"

#include <math.h>
#include <stddef.h>

/* ------------------------------------------------------------ units */

int32_t linak_raw_to_mm(uint16_t raw, uint16_t base_01mm)
{
    return ((int32_t)base_01mm + (int32_t)raw + 5) / 10;
}

uint16_t linak_mm_to_raw(int32_t mm, uint16_t base_01mm)
{
    const int32_t v = mm * 10 - (int32_t)base_01mm;
    if (v < 0) {
        return 0;
    }
    if (v > 0xffff) {
        return 0xffff;
    }
    return (uint16_t)v;
}

int32_t linak_clamp_mm(int32_t mm, int32_t min_mm, int32_t max_mm)
{
    if (mm < min_mm) {
        return min_mm;
    }
    if (mm > max_mm) {
        return max_mm;
    }
    return mm;
}

uint16_t linak_mm_to_lift_pct100(int32_t mm, int32_t min_mm, int32_t max_mm)
{
    if (max_mm <= min_mm) {
        return 0;
    }
    mm = linak_clamp_mm(mm, min_mm, max_mm);
    const int32_t span = max_mm - min_mm;
    return (uint16_t)(((max_mm - mm) * 10000 + span / 2) / span);
}

int32_t linak_lift_pct100_to_mm(uint16_t pct100, int32_t min_mm, int32_t max_mm)
{
    if (max_mm <= min_mm) {
        return min_mm;
    }
    if (pct100 > 10000) {
        pct100 = 10000;
    }
    const int32_t span = max_mm - min_mm;
    return max_mm - ((int32_t)pct100 * span + 5000) / 10000;
}

uint16_t linak_cm_to_lux_measured(uint16_t cm)
{
    if (cm == 0) {
        return 0;
    }
    const double v = 10000.0 * log10((double)cm) + 1.0;
    return (uint16_t)(v + 0.5);
}

/* ------------------------------------------------------------ mailbox */

void linak_mailbox_post_stop(linak_mailbox_t *mb)
{
    mb->stop = true;
    mb->has_target = false;  /* a target posted before the stop is dropped */
}

void linak_mailbox_post_target(linak_mailbox_t *mb, int32_t target_mm)
{
    mb->has_target = true;
    mb->target_mm = target_mm;  /* replaces any target still waiting */
}

linak_mb_kind_t linak_mailbox_take(linak_mailbox_t *mb, int32_t *target_mm)
{
    if (mb->stop) {
        mb->stop = false;
        return LINAK_MB_STOP;
    }
    if (mb->has_target) {
        mb->has_target = false;
        *target_mm = mb->target_mm;
        return LINAK_MB_MOVE;
    }
    return LINAK_MB_NONE;
}

/* ------------------------------------------------------------ move */

void linak_move_cfg_default(linak_move_cfg_t *cfg)
{
    cfg->min_raw = 0;
    cfg->max_raw = 0;
    cfg->tolerance_raw = 50;   /* 5 mm */
    cfg->wrong_way_raw = 100;  /* 10 mm */
    cfg->grace_ms = 1000;
    cfg->notify_timeout_ms = 1000;
    cfg->move_timeout_ms = 30000;
    cfg->resend_ms = 300;
}

const char *linak_stop_reason_name(linak_stop_reason_t r)
{
    switch (r) {
    case LINAK_STOP_NONE: return "none";
    case LINAK_STOP_REACHED: return "reached";
    case LINAK_STOP_STALLED: return "stalled";
    case LINAK_STOP_WRONG_WAY: return "wrong_way";
    case LINAK_STOP_NO_NOTIFY: return "no_notify";
    case LINAK_STOP_TIMEOUT: return "timeout";
    case LINAK_STOP_USER: return "user";
    case LINAK_STOP_DISCONNECTED: return "disconnected";
    case LINAK_STOP_ALREADY_THERE: return "already_there";
    case LINAK_STOP_NO_HEIGHT: return "no_height";
    }
    return "unknown";
}

void linak_move_init(linak_move_t *m)
{
    *m = (linak_move_t){0};
}

/* now - then as a signed number of ms, so wrap-around and "then" in the
 * future both work. */
static int32_t elapsed(uint32_t now, uint32_t then)
{
    return (int32_t)(now - then);
}

static uint16_t clamp_raw(uint16_t raw, const linak_move_cfg_t *cfg)
{
    if (raw < cfg->min_raw) {
        return cfg->min_raw;
    }
    if (raw > cfg->max_raw) {
        return cfg->max_raw;
    }
    return raw;
}

static uint16_t dist(uint16_t a, uint16_t b)
{
    return a > b ? (uint16_t)(a - b) : (uint16_t)(b - a);
}

static linak_action_t end_move(linak_move_t *m, linak_stop_reason_t why)
{
    m->running = false;
    m->last_stop = why;
    return LINAK_ACT_STOP;
}

linak_action_t linak_move_start(linak_move_t *m, const linak_move_cfg_t *cfg, uint16_t target_raw,
                                bool have_height, uint16_t current_raw, uint32_t now_ms)
{
    if (!have_height) {
        if (m->running) {
            return end_move(m, LINAK_STOP_NO_HEIGHT);
        }
        m->last_stop = LINAK_STOP_NO_HEIGHT;
        return LINAK_ACT_NONE;
    }
    const uint16_t target = clamp_raw(target_raw, cfg);
    if (dist(current_raw, target) <= cfg->tolerance_raw) {
        if (m->running) {
            return end_move(m, LINAK_STOP_ALREADY_THERE);
        }
        m->last_stop = LINAK_STOP_ALREADY_THERE;
        return LINAK_ACT_NONE;
    }
    const bool up = target > current_raw;
    const bool same_way = m->running && m->up == up;
    m->running = true;
    m->up = up;
    m->target_raw = target;
    m->start_raw = current_raw;
    m->last_raw = current_raw;
    m->start_ms = now_ms;
    m->last_send_ms = now_ms;
    m->last_stop = LINAK_STOP_NONE;
    if (same_way) {
        /* Already moving this way: just aim somewhere else. Keep the
         * notification state so a silent link still times out. */
        return LINAK_ACT_SEND_TARGET;
    }
    m->notified = false;
    m->last_speed = 0;
    return LINAK_ACT_START;
}

linak_action_t linak_move_on_height(linak_move_t *m, const linak_move_cfg_t *cfg, uint16_t raw,
                                    int16_t speed, uint32_t now_ms)
{
    m->last_raw = raw;
    m->last_speed = speed;
    m->notified = true;
    m->last_notify_ms = now_ms;
    if (!m->running) {
        return LINAK_ACT_NONE;  /* the desk's own buttons: report only */
    }
    /* Reached, or passed it on the way. */
    if (m->up ? raw + cfg->tolerance_raw >= m->target_raw
              : raw <= m->target_raw + cfg->tolerance_raw) {
        return end_move(m, LINAK_STOP_REACHED);
    }
    /* Moved the wrong way from where it started, at any time. */
    if (m->up ? raw + cfg->wrong_way_raw < m->start_raw
              : raw > m->start_raw + cfg->wrong_way_raw) {
        return end_move(m, LINAK_STOP_WRONG_WAY);
    }
    if (elapsed(now_ms, m->start_ms) >= (int32_t)cfg->grace_ms) {
        if (speed == 0) {
            return end_move(m, LINAK_STOP_STALLED);
        }
        if ((m->up && speed < 0) || (!m->up && speed > 0)) {
            return end_move(m, LINAK_STOP_WRONG_WAY);
        }
    }
    return LINAK_ACT_NONE;
}

linak_action_t linak_move_tick(linak_move_t *m, const linak_move_cfg_t *cfg, uint32_t now_ms)
{
    if (!m->running) {
        return LINAK_ACT_NONE;
    }
    if (elapsed(now_ms, m->start_ms) >= (int32_t)cfg->move_timeout_ms) {
        return end_move(m, LINAK_STOP_TIMEOUT);
    }
    const uint32_t quiet_since = m->notified ? m->last_notify_ms : m->start_ms + cfg->grace_ms;
    if (elapsed(now_ms, quiet_since) >= (int32_t)cfg->notify_timeout_ms) {
        return end_move(m, LINAK_STOP_NO_NOTIFY);
    }
    if (elapsed(now_ms, m->last_send_ms) >= (int32_t)cfg->resend_ms) {
        m->last_send_ms = now_ms;
        return LINAK_ACT_SEND_TARGET;
    }
    return LINAK_ACT_NONE;
}

linak_action_t linak_move_stop(linak_move_t *m)
{
    return end_move(m, LINAK_STOP_USER);
}

void linak_move_disconnected(linak_move_t *m)
{
    if (m->running) {
        m->running = false;
        m->last_stop = LINAK_STOP_DISCONNECTED;
    }
    m->notified = false;
}
