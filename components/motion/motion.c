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
     * median (unlike the mean) ignores a swimmer covering < half the frame. */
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
    if (out->changed_permille >= det->cfg.area_permille) {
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

void motion_rgb565le_to_gray(const uint8_t *rgb565, uint8_t *gray, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        const uint16_t px = (uint16_t)(rgb565[2 * i] | (rgb565[2 * i + 1] << 8));
        const uint32_t r = ((px >> 11) & 0x1F) * 255u / 31u;
        const uint32_t g = ((px >> 5) & 0x3F) * 255u / 63u;
        const uint32_t b = (px & 0x1F) * 255u / 31u;
        /* BT.601 luma in fixed point: 0.299 R + 0.587 G + 0.114 B */
        gray[i] = (uint8_t)((77u * r + 150u * g + 29u * b) >> 8);
    }
}
