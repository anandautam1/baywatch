#pragma once
/*
 * Motion detection on small grayscale frames.
 *
 * Pure C, no ESP-IDF dependency: runs on the device and in the host tests.
 *
 * Each frame is compared against a slowly-adapting background. A pixel is
 * "changed" when it differs from the background by more than pixel_threshold.
 * Motion is reported when the share of changed pixels reaches area_permille.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MOTION_MAX_PIXELS (80 * 60)

typedef struct {
    uint16_t width;
    uint16_t height;
    uint8_t pixel_threshold;  /* 1..255: per-pixel change to count it */
    uint16_t area_permille;   /* 1..1000: changed share that means motion */
    uint8_t learn_shift;      /* background adapts by 1/2^learn_shift per frame */
    uint16_t warmup_frames;   /* frames that only (re)learn the background, e.g.
                                 while the camera's auto exposure settles */
    uint8_t confirm_frames;   /* consecutive changed frames needed for motion
                                 (0 or 1: a single frame is enough) */
} motion_config_t;

/* Global brightness changes (auto exposure, a cloud) shift every pixel by
 * about the same amount. The detector subtracts the median difference before
 * thresholding, so only local change counts as motion. */

typedef struct {
    motion_config_t cfg;
    uint8_t background[MOTION_MAX_PIXELS];
    bool primed;
    uint32_t frames;
    uint32_t events;          /* rising edges: still -> motion */
    bool in_motion;
    uint8_t streak;           /* consecutive frames over the area threshold */
} motion_detector_t;

typedef struct {
    uint32_t changed_pixels;
    uint16_t changed_permille;
    int16_t brightness_shift; /* median frame - background (compensated) */
    bool over_threshold;      /* this frame alone is over area_permille (not
                                 yet confirmed): fast trigger, e.g. the LED */
    bool motion;              /* this frame shows (confirmed) motion */
    bool new_event;           /* first frame of a new motion event */
} motion_result_t;

/* Returns false if the config is invalid (zero size, too many pixels, ...). */
bool motion_init(motion_detector_t *det, const motion_config_t *cfg);

/* Feed one grayscale frame (width*height bytes). The first frame, and the
 * next warmup_frames frames, replace the background and never report motion. */
bool motion_update(motion_detector_t *det, const uint8_t *gray, motion_result_t *out);

/* Average luma (0..255) of n gray pixels, rounded; 0 if n is 0. Used as a
 * light meter: a dark bay reads low. */
uint8_t motion_mean_luma(const uint8_t *gray, size_t n);

/* Convert little-endian RGB565 to 8-bit luma. n is the pixel count.
 * esp32-camera's jpg2rgb565() (esp_jpeg, swap_color_bytes = 0) writes this
 * order; reading it as big-endian turns green-channel noise into large fake
 * brightness changes. */
void motion_rgb565le_to_gray(const uint8_t *rgb565, uint8_t *gray, size_t n);

/* Smallest box factor k (1, 2, 3, ...) so that (w/k) * (h/k) fits in
 * MOTION_MAX_PIXELS. Returns 0 if w or h is 0. */
uint8_t motion_box_factor(uint16_t w, uint16_t h);

/* Little-endian RGB565 image (w x h) to luma, averaged over k x k boxes.
 * Output is (w/k) x (h/k); leftover edge pixels are dropped. k >= 1. */
void motion_rgb565le_to_gray_boxed(const uint8_t *rgb565, uint16_t w, uint16_t h, uint8_t k,
                                   uint8_t *gray);

#ifdef __cplusplus
}
#endif
