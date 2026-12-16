#include "lifx.h"

#include <string.h>

#define PROTOCOL 1024
#define ADDRESSABLE (1u << 12)
#define TAGGED (1u << 13)

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, (uint16_t)v);
    put16(p + 2, (uint16_t)(v >> 16));
}

static uint16_t get16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)get16(p) | ((uint32_t)get16(p + 2) << 16);
}

size_t lifx_build(uint8_t *buf, size_t cap, uint16_t type, const uint8_t *target,
                  uint32_t source, uint8_t sequence, bool res_required, bool ack_required,
                  const uint8_t *payload, size_t payload_len)
{
    const size_t size = LIFX_HEADER_SIZE + payload_len;
    if (!buf || size > cap || size > 0xFFFF || (payload_len && !payload)) {
        return 0;
    }
    memset(buf, 0, LIFX_HEADER_SIZE);
    /* Frame header */
    put16(buf, (uint16_t)size);
    put16(buf + 2, (uint16_t)(PROTOCOL | ADDRESSABLE | (target ? 0 : TAGGED)));
    put32(buf + 4, source);
    /* Frame address: target, 6 reserved, flags, sequence */
    if (target) {
        memcpy(buf + 8, target, LIFX_TARGET_SIZE);
    }
    buf[22] = (uint8_t)((res_required ? 1 : 0) | (ack_required ? 2 : 0));
    buf[23] = sequence;
    /* Protocol header: 8 reserved, type, 2 reserved */
    put16(buf + 32, type);
    if (payload_len) {
        memcpy(buf + LIFX_HEADER_SIZE, payload, payload_len);
    }
    return size;
}

size_t lifx_get_service(uint8_t *buf, size_t cap, uint32_t source, uint8_t sequence)
{
    return lifx_build(buf, cap, LIFX_GET_SERVICE, NULL, source, sequence, true, false, NULL, 0);
}

size_t lifx_light_get(uint8_t *buf, size_t cap, const uint8_t *target, uint32_t source,
                      uint8_t sequence)
{
    if (!target) {
        return 0;
    }
    return lifx_build(buf, cap, LIFX_LIGHT_GET, target, source, sequence, true, false, NULL, 0);
}

size_t lifx_light_set_power(uint8_t *buf, size_t cap, const uint8_t *target, uint32_t source,
                            uint8_t sequence, bool on, uint32_t duration_ms)
{
    if (!target) {
        return 0;
    }
    uint8_t p[6];
    put16(p, on ? 0xFFFF : 0);
    put32(p + 2, duration_ms);
    return lifx_build(buf, cap, LIFX_LIGHT_SET_POWER, target, source, sequence, false, true, p,
                      sizeof(p));
}

size_t lifx_light_set_color(uint8_t *buf, size_t cap, const uint8_t *target, uint32_t source,
                            uint8_t sequence, const lifx_hsbk_t *color, uint32_t duration_ms)
{
    if (!target || !color) {
        return 0;
    }
    uint8_t p[13] = {0};  /* reserved, hue, saturation, brightness, kelvin, duration */
    put16(p + 1, color->hue);
    put16(p + 3, color->saturation);
    put16(p + 5, color->brightness);
    put16(p + 7, color->kelvin);
    put32(p + 9, duration_ms);
    return lifx_build(buf, cap, LIFX_LIGHT_SET_COLOR, target, source, sequence, false, true, p,
                      sizeof(p));
}

bool lifx_parse(const uint8_t *buf, size_t len, lifx_header_t *hdr, const uint8_t **payload,
                size_t *payload_len)
{
    if (!buf || !hdr || len < LIFX_HEADER_SIZE) {
        return false;
    }
    const uint16_t size = get16(buf);
    const uint16_t proto = get16(buf + 2);
    if (size < LIFX_HEADER_SIZE || size > len || (proto & 0x0FFF) != PROTOCOL ||
        !(proto & ADDRESSABLE)) {
        return false;
    }
    hdr->size = size;
    hdr->tagged = (proto & TAGGED) != 0;
    hdr->source = get32(buf + 4);
    memcpy(hdr->target, buf + 8, LIFX_TARGET_SIZE);
    hdr->sequence = buf[23];
    hdr->type = get16(buf + 32);
    if (payload) {
        *payload = buf + LIFX_HEADER_SIZE;
    }
    if (payload_len) {
        *payload_len = size - LIFX_HEADER_SIZE;
    }
    return true;
}

bool lifx_parse_state_service(const uint8_t *payload, size_t len, uint8_t *service,
                              uint32_t *port)
{
    if (!payload || len < 5 || !service || !port) {
        return false;
    }
    *service = payload[0];
    *port = get32(payload + 1);
    return true;
}

bool lifx_parse_light_state(const uint8_t *payload, size_t len, lifx_light_state_t *out)
{
    /* hsbk 8, reserved 2, power 2, label 32, reserved 8 */
    if (!payload || !out || len < 52) {
        return false;
    }
    out->color.hue = get16(payload);
    out->color.saturation = get16(payload + 2);
    out->color.brightness = get16(payload + 4);
    out->color.kelvin = get16(payload + 6);
    out->power = get16(payload + 10) != 0;
    memcpy(out->label, payload + 12, LIFX_LABEL_SIZE);
    out->label[LIFX_LABEL_SIZE] = '\0';
    return true;
}

uint8_t lifx_brightness_percent(uint16_t brightness)
{
    return (uint8_t)((brightness * 100u + 32767u) / 65535u);
}

uint16_t lifx_brightness_from_percent(uint8_t percent)
{
    if (percent >= 100) {
        return 0xFFFF;
    }
    return (uint16_t)((percent * 65535u + 50u) / 100u);
}

void lifx_target_to_id(const uint8_t *target, char *out)
{
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 6; i++) {
        out[2 * i] = hex[target[i] >> 4];
        out[2 * i + 1] = hex[target[i] & 0xF];
    }
    out[12] = '\0';
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

bool lifx_target_from_id(const char *id, uint8_t *target)
{
    if (!id || !target || strlen(id) != 12) {
        return false;
    }
    uint8_t t[LIFX_TARGET_SIZE] = {0};
    for (int i = 0; i < 6; i++) {
        const int hi = hexval(id[2 * i]), lo = hexval(id[2 * i + 1]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        t[i] = (uint8_t)(hi << 4 | lo);
    }
    memcpy(target, t, sizeof(t));
    return true;
}
