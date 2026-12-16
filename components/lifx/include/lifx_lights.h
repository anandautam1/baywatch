/*
 * Known LIFX lights and the "movement turns lights on" routine.
 * Pure logic (no sockets, no ESP-IDF), so it is host-tested.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lifx.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LIFX_MAX_LIGHTS 16
#define LIFX_OFFLINE_MS 30000   /* no answer for this long: offline */

typedef struct {
    uint8_t target[LIFX_TARGET_SIZE];
    uint32_t ip;                /* IPv4, network byte order */
    uint16_t port;
    lifx_light_state_t state;
    bool have_state;            /* a LightState has arrived */
    int64_t last_seen_ms;
    bool in_routine;            /* the owner picked it for the routine */
    bool routine_on;            /* the routine switched it on (and will switch it off) */
} lifx_light_t;

typedef struct {
    lifx_light_t light[LIFX_MAX_LIGHTS];
    size_t count;
} lifx_registry_t;

/* Index of target, or -1. */
int lifx_registry_find(const lifx_registry_t *reg, const uint8_t *target);

/* Add or update a light seen at ip:port. Returns its index, -1 if full. */
int lifx_registry_upsert(lifx_registry_t *reg, const uint8_t *target, uint32_t ip,
                         uint16_t port, int64_t now_ms);

bool lifx_light_online(const lifx_light_t *l, int64_t now_ms);

typedef struct {
    bool enabled;
    bool only_dark;             /* only when the bay is dark */
    uint8_t dark_luma;          /* mean luma (0..255) below this = dark */
    uint16_t off_after_s;       /* switch off after this long without movement */
} lifx_routine_cfg_t;

typedef struct {
    bool active;                /* lights are on because of the routine */
    int64_t last_motion_ms;
} lifx_routine_t;

/* Movement seen (confirmed event or ongoing motion). Marks routine_on on the
 * picked lights that are online and off, and returns how many to switch on
 * (0 if disabled, too bright, or already active: then it only extends the
 * timer). mean_luma is the bay's average brightness. */
size_t lifx_routine_motion(lifx_routine_t *rt, const lifx_routine_cfg_t *cfg,
                           lifx_registry_t *reg, int64_t now_ms, uint8_t mean_luma);

/* Call periodically. Returns true when the lights the routine switched on
 * (routine_on) must go off now: quiet for off_after_s, or routine disabled.
 * The caller switches them off and then clears routine_on. */
bool lifx_routine_tick(lifx_routine_t *rt, const lifx_routine_cfg_t *cfg, int64_t now_ms);

#ifdef __cplusplus
}
#endif
