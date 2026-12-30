#pragma once
/*
 * Units, limits and the move state machine for a Linak desk. Plain C, no
 * ESP-IDF includes, host tested (tests/host/test_linak.cpp).
 *
 * The desk is motorised furniture that can be started from another room,
 * so everything that decides whether it moves lives here, where it is
 * tested:
 *   - every target is clamped to the configured limits;
 *   - a move stops when the target is reached, when the desk stops short
 *     (speed 0 after the start-up grace period), when it moves the wrong
 *     way, when no height notification arrives for notify_timeout_ms, or
 *     when move_timeout_ms is over;
 *   - a lost connection abandons the move; nothing ever resumes it;
 *   - Stop wins over anything queued, and a new target replaces the old one;
 *   - a running desk never gets a different target: it would stop and ignore
 *     every target until a stop and a rest (seen on a real desk, 2026-12-30).
 *     So: stop, wait settle_ms at rest, then start towards the newest target;
 *   - height changes while no move is running (the desk's own buttons) are
 *     only reported.
 * The desk's own collision detection stays in charge: none of this is a
 * collision detector.
 */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------ units */

/* Height above the floor in mm (rounded to nearest) from raw + base. */
int32_t linak_raw_to_mm(uint16_t raw, uint16_t base_01mm);
/* Raw height for a floor height in mm, clamped to 0..65535. */
uint16_t linak_mm_to_raw(int32_t mm, uint16_t base_01mm);

/* Clamp mm into [min_mm, max_mm]. */
int32_t linak_clamp_mm(int32_t mm, int32_t min_mm, int32_t max_mm);

/* Matter Window Covering lift, in 1/100 %: 0 = fully open = max_mm (desk
 * highest), 10000 = fully closed = min_mm (desk lowest). Out-of-range
 * inputs are clamped. */
uint16_t linak_mm_to_lift_pct100(int32_t mm, int32_t min_mm, int32_t max_mm);
int32_t linak_lift_pct100_to_mm(uint16_t pct100, int32_t min_mm, int32_t max_mm);

/* Fake lux for showing cm in apps that only know light sensors:
 * 72 cm -> 72 lux -> MeasuredValue = 10000 * log10(lux) + 1. 0 for 0 cm. */
uint16_t linak_cm_to_lux_measured(uint16_t cm);

/* ------------------------------------------------------------ mailbox */

/* Commands from HTTP or Matter to the one task that owns the desk. Stop has
 * priority: it is taken before a target and drops any target posted
 * before it. A new target replaces the one waiting. The caller provides
 * the lock. */
typedef struct {
    bool stop;
    bool has_target;
    int32_t target_mm;
} linak_mailbox_t;

typedef enum { LINAK_MB_NONE, LINAK_MB_STOP, LINAK_MB_MOVE } linak_mb_kind_t;

void linak_mailbox_post_stop(linak_mailbox_t *mb);
void linak_mailbox_post_target(linak_mailbox_t *mb, int32_t target_mm);
/* Take the next command; target_mm is set for LINAK_MB_MOVE. */
linak_mb_kind_t linak_mailbox_take(linak_mailbox_t *mb, int32_t *target_mm);

/* ------------------------------------------------------------ move */

typedef struct {
    uint16_t min_raw, max_raw;     /* limits, raw; targets are clamped here */
    uint16_t tolerance_raw;        /* within this of the target = reached */
    uint16_t wrong_way_raw;        /* this far the wrong way = stop */
    uint32_t grace_ms;             /* after start: speed 0 and silence allowed */
    uint32_t notify_timeout_ms;    /* no height notification this long = stop */
    uint32_t move_timeout_ms;      /* whole move longer than this = stop */
    uint32_t resend_ms;            /* how often the target is written again */
    uint32_t settle_ms;            /* rest after a stop or motion before a start */
    uint32_t settle_max_ms;        /* still not at rest this long = give up */
} linak_move_cfg_t;

/* Defaults: tolerance 5 mm, wrong way 10 mm, grace 1 s, notify timeout 1 s,
 * resend 300 ms, settle 600 ms (at most 3 s); the caller sets min_raw, max_raw and move_timeout_ms. */
void linak_move_cfg_default(linak_move_cfg_t *cfg);

typedef enum {
    LINAK_STOP_NONE = 0,
    LINAK_STOP_REACHED,      /* within tolerance of the target */
    LINAK_STOP_STALLED,      /* speed 0 short of the target after the grace period */
    LINAK_STOP_WRONG_WAY,    /* moving or moved away from the target */
    LINAK_STOP_NO_NOTIFY,    /* no height notification for notify_timeout_ms */
    LINAK_STOP_TIMEOUT,      /* move_timeout_ms over */
    LINAK_STOP_USER,         /* Stop requested */
    LINAK_STOP_DISCONNECTED, /* BLE link lost: move abandoned, never resumed */
    LINAK_STOP_ALREADY_THERE,/* start: already within tolerance */
    LINAK_STOP_NO_HEIGHT,    /* start: current height unknown */
} linak_stop_reason_t;

const char *linak_stop_reason_name(linak_stop_reason_t r);

typedef enum {
    LINAK_ACT_NONE = 0,
    LINAK_ACT_START,       /* write wake, stop, then the target */
    LINAK_ACT_SEND_TARGET, /* write the target again */
    LINAK_ACT_STOP,        /* write stop, then LINAK_INPUT_STOP */
} linak_action_t;

typedef struct {
    bool running;
    bool up;                 /* direction of the running move */
    uint16_t target_raw;     /* clamped */
    uint16_t start_raw;
    uint16_t last_raw;
    int16_t last_speed;
    bool notified;           /* a notification arrived since the start */
    bool waiting;            /* running, but resting before the start */
    bool rested;             /* no stop or motion since rest_ms yet (boot) */
    uint32_t rest_ms;        /* last stop sent or last motion seen */
    uint32_t wait_ms;        /* when waiting began */
    uint32_t start_ms;
    uint32_t last_notify_ms;
    uint32_t last_send_ms;
    linak_stop_reason_t last_stop;
} linak_move_t;

void linak_move_init(linak_move_t *m);

/* Start (or replace) a move to target_raw from the current height. The
 * target is clamped to the limits. Returns LINAK_ACT_START, or
 * LINAK_ACT_STOP to end the old move first (linak_move_tick then returns
 * LINAK_ACT_START after the rest), or
 * LINAK_ACT_STOP if a running move ends because the new target is already
 * reached, or LINAK_ACT_NONE (resting, or nothing to do). */
linak_action_t linak_move_start(linak_move_t *m, const linak_move_cfg_t *cfg, uint16_t target_raw,
                                bool have_height, uint16_t current_raw, uint32_t now_ms);

/* A height notification. Returns LINAK_ACT_STOP when the move must end. */
linak_action_t linak_move_on_height(linak_move_t *m, const linak_move_cfg_t *cfg, uint16_t raw,
                                    int16_t speed, uint32_t now_ms);

/* Call often (every 50 ms or so). Returns LINAK_ACT_SEND_TARGET when the
 * target is due again, LINAK_ACT_START when the rest is over,
 * LINAK_ACT_STOP on a timeout. */
linak_action_t linak_move_tick(linak_move_t *m, const linak_move_cfg_t *cfg, uint32_t now_ms);

/* Stop requested. Returns LINAK_ACT_STOP (always: stopping an idle desk is
 * harmless and also ends a move started from another app). */
linak_action_t linak_move_stop(linak_move_t *m, uint32_t now_ms);

/* BLE link lost: forget the move, nothing to send. */
void linak_move_disconnected(linak_move_t *m);

#ifdef __cplusplus
}
#endif
