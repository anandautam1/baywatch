#pragma once
/*
 * Camera pin maps for the M5Stack M5Cam family (ESP32 + OV2640).
 *
 * The revisions differ in three pins: SCCB SDA (25 or 22), VSYNC (22 or 25)
 * and D0 (17 on boards without PSRAM, 32 on boards with PSRAM, because
 * PSRAM uses GPIO 16/17). The firmware tries each map at boot and keeps the
 * first that gives a valid JPEG frame.
 *
 * Pure data: no ESP-IDF dependency, so it is checked by the host tests.
 */
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *name;
    bool needs_no_psram;  /* uses GPIO 17, which PSRAM occupies */
    int pwdn, reset, xclk, sda, scl;
    int d[8];             /* D0..D7 (esp32-camera calls them Y2..Y9) */
    int vsync, href, pclk;
} m5cam_pinmap_t;

/* Candidate maps, in the order to try them given whether PSRAM is present. */
size_t m5cam_board_candidates(bool psram, const m5cam_pinmap_t **out, size_t max);

/* All known maps (for tests). */
extern const m5cam_pinmap_t m5cam_pinmaps[];
extern const size_t m5cam_pinmap_count;

#ifdef __cplusplus
}
#endif
