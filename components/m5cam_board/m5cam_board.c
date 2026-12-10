#include "m5cam_board.h"

/* Sources: M5Stack camera docs and the esp32-camera / Arduino camera_pins.h
 * definitions (CAMERA_MODEL_M5STACK_ESP32CAM, _PSRAM, _V2_PSRAM). */
const m5cam_pinmap_t m5cam_pinmaps[] = {
    {
        .name = "M5Cam (no PSRAM, SDA 25)",
        .needs_no_psram = true,
        .pwdn = -1, .reset = 15, .xclk = 27, .sda = 25, .scl = 23,
        .d = {17, 35, 34, 5, 39, 18, 36, 19},
        .vsync = 22, .href = 26, .pclk = 21,
    },
    {
        .name = "M5Cam (no PSRAM, SDA 22)",
        .needs_no_psram = true,
        .pwdn = -1, .reset = 15, .xclk = 27, .sda = 22, .scl = 23,
        .d = {17, 35, 34, 5, 39, 18, 36, 19},
        .vsync = 25, .href = 26, .pclk = 21,
    },
    {
        .name = "M5Camera A (PSRAM, SDA 25)",
        .needs_no_psram = false,
        .pwdn = -1, .reset = 15, .xclk = 27, .sda = 25, .scl = 23,
        .d = {32, 35, 34, 5, 39, 18, 36, 19},
        .vsync = 22, .href = 26, .pclk = 21,
    },
    {
        .name = "M5Camera B (PSRAM, SDA 22)",
        .needs_no_psram = false,
        .pwdn = -1, .reset = 15, .xclk = 27, .sda = 22, .scl = 23,
        .d = {32, 35, 34, 5, 39, 18, 36, 19},
        .vsync = 25, .href = 26, .pclk = 21,
    },
};

const size_t m5cam_pinmap_count = sizeof(m5cam_pinmaps) / sizeof(m5cam_pinmaps[0]);

size_t m5cam_board_candidates(bool psram, const m5cam_pinmap_t **out, size_t max)
{
    size_t n = 0;
    /* Without PSRAM, GPIO 17 is free and most likely D0: try those maps
     * first, then the GPIO 32 ones. With PSRAM, GPIO 17 is taken. */
    for (int pass = 0; pass < 2; pass++) {
        const bool want_no_psram = (pass == 0) ? !psram : psram;
        for (size_t i = 0; i < m5cam_pinmap_count && n < max; i++) {
            const m5cam_pinmap_t *m = &m5cam_pinmaps[i];
            if (m->needs_no_psram != want_no_psram) {
                continue;
            }
            if (psram && m->needs_no_psram) {
                continue;
            }
            out[n++] = m;
        }
    }
    return n;
}
