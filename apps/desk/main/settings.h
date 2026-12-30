#pragma once
/* Desk settings in NVS (namespace "desk"). Never a move: nothing stored here
 * is ever used to start the desk at boot. */
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool chosen;
    uint8_t addr[6];       /* NimBLE order (least significant byte first) */
    uint8_t addr_type;
    char name[32];
    int32_t sit_mm;        /* 0 = not set: use Kconfig default */
    int32_t stand_mm;
    uint16_t base_01mm;    /* 0 = no override */
} desk_settings_t;

void settings_load(desk_settings_t *s);
void settings_save(const desk_settings_t *s);
