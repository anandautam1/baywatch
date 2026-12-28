#pragma once
/*
 * The desk task: the only code that talks to the desk over Bluetooth LE.
 *
 * HTTP handlers, Matter callbacks and the display never touch NimBLE. They
 * post a command (desk_move_mm, desk_stop, desk_scan, desk_choose) or copy a
 * snapshot (desk_view, desk_found). Move safety lives in components/linak
 * (linak_move.h) and is host tested.
 */
#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "linak_move.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    DESK_LINK_NONE,        /* no desk chosen yet: scan and pick one */
    DESK_LINK_WAIT,        /* waiting to (re)connect, with backoff */
    DESK_LINK_CONNECTING,
    DESK_LINK_PAIRING,     /* encrypting; first time: press the desk's pairing button */
    DESK_LINK_SETUP,       /* discovering services, reading the base height */
    DESK_LINK_READY,
} desk_link_t;

const char *desk_link_name(desk_link_t l);

typedef struct {
    desk_link_t link;
    bool chosen;
    char addr[18];          /* aa:bb:cc:dd:ee:ff */
    char name[32];
    bool have_height;       /* false while disconnected: never show a stale height */
    int32_t height_mm;
    uint16_t raw;
    int16_t speed;          /* 0.01 mm/s */
    bool moving;            /* a move started by this firmware is running */
    int32_t target_mm;      /* valid while moving */
    int32_t min_mm, max_mm; /* limits every target is clamped to */
    int32_t sit_mm, stand_mm;
    int32_t base_mm;
    const char *base_source; /* "desk", "nvs", "kconfig" or "fallback" */
    linak_stop_reason_t last_stop;
    bool scanning;
    char last_error[64];
} desk_view_t;

#define DESK_MAX_FOUND 8

typedef struct {
    char addr[18];
    uint8_t addr_type;      /* as advertised (public 0 / random 1) */
    char name[32];
    int8_t rssi;
    bool by_uuid;           /* advertised the Linak control service */
} desk_found_t;

esp_err_t desk_start(void);

void desk_view(desk_view_t *out);
/* Scan results (from the last desk_scan). Returns how many. */
int desk_found(desk_found_t *out, int max);

/* Ask for a move. The target is clamped to the limits. Returns false if no
 * desk is connected (nothing is queued then: a move never waits for a
 * connection). */
bool desk_move_mm(int32_t mm, const char *who);
/* Stop now. Has priority over anything queued. */
void desk_stop(const char *who);

void desk_scan(void);
/* Choose a desk from the scan results (or forget it with addr ""). */
bool desk_choose(const char *addr);

/* Save the current height as a preset. which: "sit" or "stand". */
bool desk_save_preset(const char *which);
/* Calibrate: the tape-measure height now is mm; 0 clears the override. */
bool desk_calibrate(int32_t mm);

#ifdef __cplusplus
}
#endif
