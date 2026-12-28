#pragma once
/*
 * Linak desk protocol (DPG / "Desk Panel Gateway" over Bluetooth LE).
 *
 * Unofficial and reverse-engineered. Checked against the source of two
 * MIT-licensed projects, not against a desk:
 *   - krzmaz/LinakDeskEsp32Controller (C++, NimBLE on ESP32)
 *   - rhyst/linak-controller (Python, bleak)
 * This file is our own code. Plain C, no ESP-IDF includes, host tested
 * (tests/host/test_linak.cpp).
 *
 * Units:
 *   raw   height above the desk's lowest point, in 0.1 mm (uint16)
 *   base  height of the lowest point above the floor, in 0.1 mm
 *   mm    height above the floor: (base + raw) / 10
 *   speed 0.01 mm/s, signed, 0 = stopped
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* All UUIDs are 99faXXXX-338a-1024-8a49-009c0215f78a. */
#define LINAK_UUID_CONTROL_SVC 0x0001
#define LINAK_UUID_CONTROL_CHR 0x0002 /* 2-byte commands below */
#define LINAK_UUID_DPG_SVC 0x0010
#define LINAK_UUID_DPG_CHR 0x0011     /* DPG commands, replies by notification */
#define LINAK_UUID_OUTPUT_SVC 0x0020
#define LINAK_UUID_OUTPUT_CHR 0x0021  /* height + speed, read or notify */
#define LINAK_UUID_INPUT_SVC 0x0030
#define LINAK_UUID_INPUT_CHR 0x0031   /* target height, uint16 LE */

/* Fill a 128-bit UUID in NimBLE / Bluetooth little-endian byte order. */
void linak_uuid128(uint16_t xxxx, uint8_t out[16]);

/* Control commands, written to LINAK_UUID_CONTROL_CHR as 2 bytes (cmd, 0). */
#define LINAK_CMD_MOVE_DOWN 0x46
#define LINAK_CMD_MOVE_UP 0x47
#define LINAK_CMD_WAKE 0xFE
#define LINAK_CMD_STOP 0xFF
void linak_control_cmd(uint8_t cmd, uint8_t out[2]);

/* Written to LINAK_UUID_INPUT_CHR after a stop to end a reference move. */
#define LINAK_INPUT_STOP 0x8001

void linak_encode_u16(uint16_t v, uint8_t out[2]);

/* Height packet from LINAK_UUID_OUTPUT_CHR: bytes 0-1 uint16 LE raw height,
 * bytes 2-3 int16 LE speed. False if shorter than 4 bytes. */
bool linak_decode_height_speed(const uint8_t *buf, size_t len, uint16_t *raw, int16_t *speed);

/* DPG commands */
#define LINAK_DPG_CAPABILITIES 0x80
#define LINAK_DPG_BASE_OFFSET 0x81
#define LINAK_DPG_USER_ID 0x86
#define LINAK_DPG_MAX 24 /* longest DPG packet we build or accept */

/* Read request: 7F cmd 00. Returns 3. */
size_t linak_dpg_read(uint8_t cmd, uint8_t out[3]);
/* Write request: 7F cmd 80 data... Returns its length, 0 if it does not fit. */
size_t linak_dpg_write(uint8_t cmd, const uint8_t *data, size_t len, uint8_t *out, size_t cap);

/* A DPG reply is valid when byte 0 is 0x01. Its payload starts at byte 2. */
bool linak_dpg_reply_ok(const uint8_t *reply, size_t len);

/* Base height from the reply to LINAK_DPG_BASE_OFFSET: byte 0 = 0x01,
 * byte 1 > 0x01, uint16 LE at bytes 3-4 in 0.1 mm. */
bool linak_parse_base(const uint8_t *reply, size_t len, uint16_t *base_01mm);

/* User ID (LINAK_DPG_USER_ID). The DPG1C panel needs the first ID byte to
 * be 1. If the reply's first ID byte (byte 2) is not 1, build the write
 * request that sets it, keeping the other bytes, and return its length.
 * Return 0 if no write is needed or the reply is not valid. */
size_t linak_user_id_fix(const uint8_t *reply, size_t len, uint8_t *out, size_t cap);

#ifdef __cplusplus
}
#endif
