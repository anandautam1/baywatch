#pragma once
#include <stdbool.h>
#include <stdint.h>

#define WATCH_EVENT_LOG 8

typedef struct {
    uint32_t frames;            /* frames analysed */
    uint32_t events;            /* motion events so far */
    uint16_t last_permille;     /* changed area in the latest frame */
    bool in_motion;
    uint32_t event_uptime_s[WATCH_EVENT_LOG];  /* newest first */
    uint16_t event_permille[WATCH_EVENT_LOG];
    uint8_t event_count;        /* valid entries in the log */
    uint8_t mean_luma;          /* bay brightness 0..255 (light meter) */
} watch_status_t;

/* Start the bay watcher: a task that checks frames for motion. */
void watch_start(void);
void watch_get_status(watch_status_t *out);

/* Forget the background (e.g. after flipping the image) and warm up again. */
void watch_relearn(void);
