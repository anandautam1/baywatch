#include "lifx_lights.h"

#include <string.h>

int lifx_registry_find(const lifx_registry_t *reg, const uint8_t *target)
{
    for (size_t i = 0; i < reg->count; i++) {
        if (memcmp(reg->light[i].target, target, LIFX_TARGET_SIZE) == 0) {
            return (int)i;
        }
    }
    return -1;
}

int lifx_registry_upsert(lifx_registry_t *reg, const uint8_t *target, uint32_t ip,
                         uint16_t port, int64_t now_ms)
{
    int i = lifx_registry_find(reg, target);
    if (i < 0) {
        if (reg->count >= LIFX_MAX_LIGHTS) {
            return -1;
        }
        i = (int)reg->count++;
        memset(&reg->light[i], 0, sizeof(reg->light[i]));
        memcpy(reg->light[i].target, target, LIFX_TARGET_SIZE);
    }
    reg->light[i].ip = ip;
    reg->light[i].port = port;
    reg->light[i].last_seen_ms = now_ms;
    return i;
}

bool lifx_light_online(const lifx_light_t *l, int64_t now_ms)
{
    return now_ms - l->last_seen_ms < LIFX_OFFLINE_MS;
}

size_t lifx_routine_motion(lifx_routine_t *rt, const lifx_routine_cfg_t *cfg,
                           lifx_registry_t *reg, int64_t now_ms, uint8_t mean_luma)
{
    if (!cfg->enabled) {
        return 0;
    }
    if (rt->active) {
        rt->last_motion_ms = now_ms;  /* still moving: keep the lights on */
        return 0;
    }
    if (cfg->only_dark && mean_luma >= cfg->dark_luma) {
        return 0;
    }
    size_t n = 0;
    for (size_t i = 0; i < reg->count; i++) {
        lifx_light_t *l = &reg->light[i];
        /* Only lights that are off: never take over one someone switched on. */
        if (l->in_routine && l->have_state && !l->state.power && lifx_light_online(l, now_ms)) {
            l->routine_on = true;
            n++;
        }
    }
    if (n > 0) {
        rt->active = true;
        rt->last_motion_ms = now_ms;
    }
    return n;
}

bool lifx_routine_tick(lifx_routine_t *rt, const lifx_routine_cfg_t *cfg, int64_t now_ms)
{
    if (!rt->active) {
        return false;
    }
    if (!cfg->enabled || now_ms - rt->last_motion_ms >= (int64_t)cfg->off_after_s * 1000) {
        rt->active = false;
        return true;
    }
    return false;
}
