#include "linak.h"

#include <string.h>

void linak_uuid128(uint16_t xxxx, uint8_t out[16])
{
    /* 99faXXXX-338a-1024-8a49-009c0215f78a, least significant byte first */
    static const uint8_t k_base[16] = {0x8a, 0xf7, 0x15, 0x02, 0x9c, 0x00, 0x49, 0x8a,
                                       0x24, 0x10, 0x8a, 0x33, 0x00, 0x00, 0xfa, 0x99};
    memcpy(out, k_base, 16);
    out[12] = (uint8_t)(xxxx & 0xff);
    out[13] = (uint8_t)(xxxx >> 8);
}

void linak_encode_u16(uint16_t v, uint8_t out[2])
{
    out[0] = (uint8_t)(v & 0xff);
    out[1] = (uint8_t)(v >> 8);
}

void linak_control_cmd(uint8_t cmd, uint8_t out[2])
{
    out[0] = cmd;
    out[1] = 0;
}

static uint16_t get_u16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

bool linak_decode_height_speed(const uint8_t *buf, size_t len, uint16_t *raw, int16_t *speed)
{
    if (!buf || len < 4) {
        return false;
    }
    *raw = get_u16(buf);
    *speed = (int16_t)get_u16(buf + 2);
    return true;
}

size_t linak_dpg_read(uint8_t cmd, uint8_t out[3])
{
    out[0] = 0x7f;
    out[1] = cmd;
    out[2] = 0x00;
    return 3;
}

size_t linak_dpg_write(uint8_t cmd, const uint8_t *data, size_t len, uint8_t *out, size_t cap)
{
    if (cap < 3 || len > cap - 3) {
        return 0;
    }
    out[0] = 0x7f;
    out[1] = cmd;
    out[2] = 0x80;
    if (len) {
        memcpy(out + 3, data, len);
    }
    return 3 + len;
}

bool linak_dpg_reply_ok(const uint8_t *reply, size_t len)
{
    return reply && len >= 1 && reply[0] == 0x01;
}

bool linak_parse_base(const uint8_t *reply, size_t len, uint16_t *base_01mm)
{
    if (!linak_dpg_reply_ok(reply, len) || len < 5 || reply[1] <= 0x01) {
        return false;
    }
    *base_01mm = get_u16(reply + 3);
    return true;
}

size_t linak_user_id_fix(const uint8_t *reply, size_t len, uint8_t *out, size_t cap)
{
    if (!linak_dpg_reply_ok(reply, len) || len < 3 || reply[2] == 0x01) {
        return 0;
    }
    const size_t id_len = len - 2;
    const size_t n = linak_dpg_write(LINAK_DPG_USER_ID, reply + 2, id_len, out, cap);
    if (n) {
        out[3] = 0x01;
    }
    return n;
}
