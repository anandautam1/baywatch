#include "settings.h"

#include <string.h>

#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "settings";
#define NS "desk"

void settings_load(desk_settings_t *s)
{
    memset(s, 0, sizeof(*s));
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) {
        return;
    }
    size_t len = sizeof(s->addr);
    uint8_t u8;
    if (nvs_get_blob(h, "addr", s->addr, &len) == ESP_OK && len == 6 &&
        nvs_get_u8(h, "atype", &u8) == ESP_OK) {
        s->chosen = true;
        s->addr_type = u8;
    }
    len = sizeof(s->name);
    if (nvs_get_str(h, "name", s->name, &len) != ESP_OK) {
        s->name[0] = '\0';
    }
    nvs_get_i32(h, "sit", &s->sit_mm);
    nvs_get_i32(h, "stand", &s->stand_mm);
    nvs_get_u16(h, "base", &s->base_01mm);
    nvs_close(h);
}

void settings_save(const desk_settings_t *s)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) {
        ESP_LOGE(TAG, "cannot open NVS");
        return;
    }
    if (s->chosen) {
        nvs_set_blob(h, "addr", s->addr, 6);
        nvs_set_u8(h, "atype", s->addr_type);
        nvs_set_str(h, "name", s->name);
    } else {
        nvs_erase_key(h, "addr");
        nvs_erase_key(h, "atype");
        nvs_erase_key(h, "name");
    }
    nvs_set_i32(h, "sit", s->sit_mm);
    nvs_set_i32(h, "stand", s->stand_mm);
    if (s->base_01mm) {
        nvs_set_u16(h, "base", s->base_01mm);
    } else {
        nvs_erase_key(h, "base");
    }
    if (nvs_commit(h) != ESP_OK) {
        ESP_LOGE(TAG, "NVS commit failed");
    }
    nvs_close(h);
}
