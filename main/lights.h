#pragma once

/* LIFX lights on the local network: discovery, state, control, and the
 * "movement in the bay turns lights on" routine. One task owns one UDP
 * socket; everything else talks to it through a queue. */

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "lifx_lights.h"

/* Start the lights task (station mode only: in AP mode there are no bulbs). */
esp_err_t lights_start(void);

/* Ask every LIFX device on the network to report (GetService broadcast). */
void lights_scan(void);

/* Power on/off with a fade. id = 12 hex digits (MAC). */
bool lights_set_power(const char *id, bool on);

/* Brightness 0..100 %; switches the light on if it is off and percent > 0. */
bool lights_set_brightness(const char *id, uint8_t percent);

/* Routine settings; a negative value keeps the current one. Saved in NVS. */
void lights_set_routine(int enabled, int only_dark, int off_after_s);

/* Pick a light for the routine (or drop it). Saved in NVS. */
bool lights_pick(const char *id, bool picked);

/* Confirmed movement in the bay, with the bay's mean luma (0..255).
 * Cheap and non-blocking: called from the motion task. */
void lights_motion(uint8_t mean_luma);

typedef struct {
    bool running;
    lifx_registry_t reg;
    lifx_routine_cfg_t cfg;
    lifx_routine_t rt;
    int64_t now_ms;
    int64_t last_scan_ms;
} lights_view_t;

/* Copy of the current state (about 2 KB: allocate it, do not put it on a
 * small stack). */
void lights_snapshot(lights_view_t *out);
