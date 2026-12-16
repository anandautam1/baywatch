/*
 * LIFX LAN protocol: build and parse packets (no sockets, no ESP-IDF).
 *
 * Every packet is a 36-byte header plus a payload, little-endian, sent over
 * UDP port 56700. Discovery is a broadcast GetService; each bulb answers with
 * StateService (its MAC as "target" and its UDP port). Spec:
 * https://lan.developer.lifx.com/docs/packet-contents
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LIFX_PORT 56700
#define LIFX_HEADER_SIZE 36
#define LIFX_TARGET_SIZE 8          /* 6-byte MAC + 2 zero bytes */
#define LIFX_LABEL_SIZE 32
#define LIFX_MAX_PACKET 128         /* every packet used here fits */

/* Message types used by Baywatch. */
enum {
    LIFX_GET_SERVICE = 2,
    LIFX_STATE_SERVICE = 3,
    LIFX_ACKNOWLEDGEMENT = 45,
    LIFX_LIGHT_GET = 101,
    LIFX_LIGHT_SET_COLOR = 102,
    LIFX_LIGHT_STATE = 107,
    LIFX_LIGHT_SET_POWER = 117,
    LIFX_LIGHT_STATE_POWER = 118,
};

#define LIFX_SERVICE_UDP 1

typedef struct {
    uint16_t hue;         /* 0..65535 = 0..360 degrees */
    uint16_t saturation;  /* 0..65535 */
    uint16_t brightness;  /* 0..65535 */
    uint16_t kelvin;      /* 1500..9000 */
} lifx_hsbk_t;

typedef struct {
    uint16_t size;        /* whole packet, header included */
    uint16_t type;
    uint32_t source;      /* echoed back by the bulb: tells our replies apart */
    uint8_t target[LIFX_TARGET_SIZE];
    uint8_t sequence;
    bool tagged;          /* sent to all devices */
} lifx_header_t;

typedef struct {
    lifx_hsbk_t color;
    bool power;                         /* on if level != 0 */
    char label[LIFX_LABEL_SIZE + 1];    /* NUL-terminated */
} lifx_light_state_t;

/* Build a packet into buf (cap bytes). target NULL = all devices (tagged).
 * Returns the packet size, or 0 if it does not fit. */
size_t lifx_build(uint8_t *buf, size_t cap, uint16_t type, const uint8_t *target,
                  uint32_t source, uint8_t sequence, bool res_required, bool ack_required,
                  const uint8_t *payload, size_t payload_len);

/* Broadcast discovery. */
size_t lifx_get_service(uint8_t *buf, size_t cap, uint32_t source, uint8_t sequence);

/* Ask one bulb for its colour, power and label (reply: LightState). */
size_t lifx_light_get(uint8_t *buf, size_t cap, const uint8_t *target, uint32_t source,
                      uint8_t sequence);

/* Power on/off with a fade of duration_ms. */
size_t lifx_light_set_power(uint8_t *buf, size_t cap, const uint8_t *target, uint32_t source,
                            uint8_t sequence, bool on, uint32_t duration_ms);

/* Colour (and brightness) with a fade of duration_ms. */
size_t lifx_light_set_color(uint8_t *buf, size_t cap, const uint8_t *target, uint32_t source,
                            uint8_t sequence, const lifx_hsbk_t *color, uint32_t duration_ms);

/* Parse and check a header: protocol 1024, addressable, size matches len.
 * On success *payload points into buf and *payload_len is its length. */
bool lifx_parse(const uint8_t *buf, size_t len, lifx_header_t *hdr, const uint8_t **payload,
                size_t *payload_len);

bool lifx_parse_state_service(const uint8_t *payload, size_t len, uint8_t *service,
                              uint32_t *port);

bool lifx_parse_light_state(const uint8_t *payload, size_t len, lifx_light_state_t *out);

/* Brightness as 0..100 % and back (rounded). */
uint8_t lifx_brightness_percent(uint16_t brightness);
uint16_t lifx_brightness_from_percent(uint8_t percent);

/* "d073d5001234" (12 hex digits of the MAC) <-> target. out needs 13 bytes. */
void lifx_target_to_id(const uint8_t *target, char *out);
bool lifx_target_from_id(const char *id, uint8_t *target);

#ifdef __cplusplus
}
#endif
