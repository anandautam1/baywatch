#include "motion.h"

#include <string.h>

bool motion_init(motion_detector_t *det, const motion_config_t *cfg)
{
    if (!det || !cfg) {
        return false;
    }
    const uint32_t pixels = (uint32_t)cfg->width * cfg->height;
    if (pixels == 0 || pixels > MOTION_MAX_PIXELS || cfg->pixel_threshold == 0 ||
        cfg->area_permille == 0 || cfg->area_permille > 1000 || cfg->learn_shift > 7) {
        return false;
    }
    memset(det, 0, sizeof(*det));
    det->cfg = *cfg;
    return true;
}

bool motion_update(motion_detector_t *det, const uint8_t *gray, motion_result_t *out)
{
    if (!det || !gray || !out) {
        return false;
    }
    const uint32_t pixels = (uint32_t)det->cfg.width * det->cfg.height;
    memset(out, 0, sizeof(*out));
    det->frames++;

    if (!det->primed || det->frames <= (uint32_t)det->cfg.warmup_frames + 1) {
        memcpy(det->background, gray, pixels);
        det->primed = true;
        return true;
    }

    /* Median difference = global brightness shift; compensate for it. The
     * median (unlike the mean) ignores a car or person covering < half the frame. */
    uint16_t hist[511] = {0};
    for (uint32_t i = 0; i < pixels; i++) {
        hist[(int)gray[i] - (int)det->background[i] + 255]++;
    }
    int shift = 0;
    for (uint32_t bin = 0, seen = 0; bin < 511; bin++) {
        seen += hist[bin];
        if (seen * 2 > pixels) {
            shift = (int)bin - 255;
            break;
        }
    }

    uint32_t changed = 0;
    for (uint32_t i = 0; i < pixels; i++) {
        const int diff = (int)gray[i] - (int)det->background[i];
        const int local = diff - shift;
        if ((local < 0 ? -local : local) > det->cfg.pixel_threshold) {
            changed++;
        }
        /* Exponential moving average; always move at least one step so the
         * background converges even when learn_shift rounds the delta to 0. */
        int step = diff >> det->cfg.learn_shift;  /* arithmetic shift */
        if (step == 0 && diff != 0) {
            step = diff > 0 ? 1 : -1;
        }
        det->background[i] = (uint8_t)((int)det->background[i] + step);
    }

    out->changed_pixels = changed;
    out->changed_permille = (uint16_t)((changed * 1000u) / pixels);
    out->brightness_shift = (int16_t)shift;
    out->over_threshold = out->changed_permille >= det->cfg.area_permille;
    if (out->over_threshold) {
        if (det->streak < 255) {
            det->streak++;
        }
    } else {
        det->streak = 0;
    }
    const uint8_t need = det->cfg.confirm_frames ? det->cfg.confirm_frames : 1;
    out->motion = det->streak >= need;
    out->new_event = out->motion && !det->in_motion;
    if (out->new_event) {
        det->events++;
    }
    det->in_motion = out->motion;
    return true;
}

uint8_t motion_mean_luma(const uint8_t *gray, size_t n)
{
    if (!gray || n == 0) {
        return 0;
    }
    uint32_t sum = 0;
    for (size_t i = 0; i < n; i++) {
        sum += gray[i];
    }
    return (uint8_t)((sum + n / 2) / n);
}

static inline uint8_t luma_le(const uint8_t *p)
{
    const uint16_t px = (uint16_t)(p[0] | (p[1] << 8));
    const uint32_t r = ((px >> 11) & 0x1F) * 255u / 31u;
    const uint32_t g = ((px >> 5) & 0x3F) * 255u / 63u;
    const uint32_t b = (px & 0x1F) * 255u / 31u;
    /* BT.601 luma in fixed point: 0.299 R + 0.587 G + 0.114 B */
    return (uint8_t)((77u * r + 150u * g + 29u * b) >> 8);
}

void motion_rgb565le_to_gray(const uint8_t *rgb565, uint8_t *gray, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        gray[i] = luma_le(&rgb565[2 * i]);
    }
}

uint8_t motion_box_factor(uint16_t w, uint16_t h)
{
    if (w == 0 || h == 0) {
        return 0;
    }
    uint8_t k = 1;
    while ((uint32_t)(w / k) * (uint32_t)(h / k) > MOTION_MAX_PIXELS) {
        k++;
    }
    return k;
}

void motion_rgb565le_to_gray_boxed(const uint8_t *rgb565, uint16_t w, uint16_t h, uint8_t k,
                                   uint8_t *gray)
{
    const uint16_t ow = w / k, oh = h / k;
    const uint32_t area = (uint32_t)k * k;
    for (uint16_t oy = 0; oy < oh; oy++) {
        for (uint16_t ox = 0; ox < ow; ox++) {
            uint32_t sum = 0;
            for (uint8_t dy = 0; dy < k; dy++) {
                const uint8_t *row = rgb565 + 2u * ((uint32_t)(oy * k + dy) * w + (uint32_t)ox * k);
                for (uint8_t dx = 0; dx < k; dx++) {
                    sum += luma_le(row + 2u * dx);
                }
            }
            gray[(uint32_t)oy * ow + ox] = (uint8_t)(sum / area);
        }
    }
}
