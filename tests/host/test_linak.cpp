#include <gtest/gtest.h>

#include <cstring>
#include <vector>

#include "linak.h"
#include "linak_move.h"

/* Packets in these tests follow the format read from the two reference
 * projects (krzmaz/LinakDeskEsp32Controller, rhyst/linak-controller). They
 * were not captured from a desk. */

namespace {

/* IKEA IDASEN as documented by rhyst/linak-controller: about 620 mm at raw 0. */
constexpr uint16_t kBase = 6200;  /* 0.1 mm */

linak_move_cfg_t Cfg()
{
    linak_move_cfg_t c;
    linak_move_cfg_default(&c);
    c.min_raw = linak_mm_to_raw(680, kBase);   /* 600 */
    c.max_raw = linak_mm_to_raw(1200, kBase);  /* 5800 */
    c.move_timeout_ms = 30000;
    return c;
}

}  // namespace

/* ------------------------------------------------------------ protocol */

TEST(LinakProtocol, Uuid128IsLittleEndian)
{
    uint8_t u[16];
    linak_uuid128(LINAK_UUID_OUTPUT_CHR, u);
    /* 99fa0021-338a-1024-8a49-009c0215f78a reversed */
    const uint8_t want[16] = {0x8a, 0xf7, 0x15, 0x02, 0x9c, 0x00, 0x49, 0x8a,
                              0x24, 0x10, 0x8a, 0x33, 0x21, 0x00, 0xfa, 0x99};
    EXPECT_EQ(0, memcmp(u, want, 16));
}

TEST(LinakProtocol, ControlCommands)
{
    uint8_t b[2];
    linak_control_cmd(LINAK_CMD_WAKE, b);
    EXPECT_EQ(0xFE, b[0]);
    EXPECT_EQ(0x00, b[1]);
    linak_control_cmd(LINAK_CMD_STOP, b);
    EXPECT_EQ(0xFF, b[0]);
    linak_control_cmd(LINAK_CMD_MOVE_UP, b);
    EXPECT_EQ(0x47, b[0]);
    linak_control_cmd(LINAK_CMD_MOVE_DOWN, b);
    EXPECT_EQ(0x46, b[0]);
    linak_encode_u16(LINAK_INPUT_STOP, b);
    EXPECT_EQ(0x01, b[0]);
    EXPECT_EQ(0x80, b[1]);
    linak_encode_u16(4500, b);
    EXPECT_EQ(0x94, b[0]);
    EXPECT_EQ(0x11, b[1]);
}

TEST(LinakProtocol, DecodeHeightSpeed)
{
    const uint8_t pkt[] = {0x94, 0x11, 0x2c, 0x01};  /* 4500 raw, +300 */
    uint16_t raw = 0;
    int16_t speed = 0;
    ASSERT_TRUE(linak_decode_height_speed(pkt, sizeof(pkt), &raw, &speed));
    EXPECT_EQ(4500, raw);
    EXPECT_EQ(300, speed);
}

TEST(LinakProtocol, DecodeNegativeSpeed)
{
    const uint8_t pkt[] = {0x00, 0x00, 0x10, 0xf1};  /* 0 raw, -3824 (38.24 mm/s down) */
    uint16_t raw = 1;
    int16_t speed = 0;
    ASSERT_TRUE(linak_decode_height_speed(pkt, sizeof(pkt), &raw, &speed));
    EXPECT_EQ(0, raw);
    EXPECT_EQ(-3824, speed);
}

TEST(LinakProtocol, DecodeShortPacketFails)
{
    const uint8_t pkt[] = {0x94, 0x11, 0x2c};
    uint16_t raw = 7;
    int16_t speed = 7;
    EXPECT_FALSE(linak_decode_height_speed(pkt, 3, &raw, &speed));
    EXPECT_FALSE(linak_decode_height_speed(pkt, 0, &raw, &speed));
    EXPECT_FALSE(linak_decode_height_speed(nullptr, 4, &raw, &speed));
    EXPECT_EQ(7, raw);
    EXPECT_EQ(7, speed);
}

TEST(LinakProtocol, DecodeLongerPacketUsesFirstFour)
{
    const uint8_t pkt[] = {0x01, 0x00, 0x00, 0x00, 0xaa, 0xbb};
    uint16_t raw;
    int16_t speed;
    ASSERT_TRUE(linak_decode_height_speed(pkt, sizeof(pkt), &raw, &speed));
    EXPECT_EQ(1, raw);
    EXPECT_EQ(0, speed);
}

TEST(LinakProtocol, DpgRequests)
{
    uint8_t b[LINAK_DPG_MAX];
    ASSERT_EQ(3u, linak_dpg_read(LINAK_DPG_BASE_OFFSET, b));
    EXPECT_EQ(0x7f, b[0]);
    EXPECT_EQ(0x81, b[1]);
    EXPECT_EQ(0x00, b[2]);
    const uint8_t data[] = {0x01, 0x02};
    ASSERT_EQ(5u, linak_dpg_write(LINAK_DPG_USER_ID, data, 2, b, sizeof(b)));
    EXPECT_EQ(0x7f, b[0]);
    EXPECT_EQ(0x86, b[1]);
    EXPECT_EQ(0x80, b[2]);
    EXPECT_EQ(0x01, b[3]);
    EXPECT_EQ(0x02, b[4]);
    EXPECT_EQ(0u, linak_dpg_write(LINAK_DPG_USER_ID, data, 2, b, 4));  /* too small */
}

TEST(LinakProtocol, ParseBase)
{
    /* 01, length 3, valid flag, 6200 (0x1838) little endian */
    const uint8_t r[] = {0x01, 0x03, 0x01, 0x38, 0x18};
    uint16_t base = 0;
    ASSERT_TRUE(linak_parse_base(r, sizeof(r), &base));
    EXPECT_EQ(6200, base);
    EXPECT_EQ(620, linak_raw_to_mm(0, base));
}

TEST(LinakProtocol, ParseBaseRejectsBadReplies)
{
    uint16_t base = 42;
    const uint8_t not_ok[] = {0x02, 0x03, 0x01, 0x38, 0x18};
    EXPECT_FALSE(linak_parse_base(not_ok, sizeof(not_ok), &base));
    const uint8_t no_data[] = {0x01, 0x01, 0x01, 0x38, 0x18};
    EXPECT_FALSE(linak_parse_base(no_data, sizeof(no_data), &base));
    const uint8_t short_r[] = {0x01, 0x03, 0x01, 0x38};
    EXPECT_FALSE(linak_parse_base(short_r, sizeof(short_r), &base));
    EXPECT_FALSE(linak_parse_base(nullptr, 5, &base));
    EXPECT_EQ(42, base);
}

TEST(LinakProtocol, UserIdFixSetsFirstByte)
{
    const uint8_t r[] = {0x01, 0x04, 0x00, 0x22, 0x33, 0x44};
    uint8_t out[LINAK_DPG_MAX];
    const size_t n = linak_user_id_fix(r, sizeof(r), out, sizeof(out));
    ASSERT_EQ(7u, n);
    const uint8_t want[] = {0x7f, 0x86, 0x80, 0x01, 0x22, 0x33, 0x44};
    EXPECT_EQ(0, memcmp(out, want, n));
}

TEST(LinakProtocol, UserIdFixNotNeeded)
{
    uint8_t out[LINAK_DPG_MAX];
    const uint8_t already[] = {0x01, 0x04, 0x01, 0x22, 0x33, 0x44};
    EXPECT_EQ(0u, linak_user_id_fix(already, sizeof(already), out, sizeof(out)));
    const uint8_t bad[] = {0x00, 0x04, 0x00, 0x22};
    EXPECT_EQ(0u, linak_user_id_fix(bad, sizeof(bad), out, sizeof(out)));
    const uint8_t empty[] = {0x01, 0x00};
    EXPECT_EQ(0u, linak_user_id_fix(empty, sizeof(empty), out, sizeof(out)));
}

/* ------------------------------------------------------------ units */

TEST(LinakUnits, RawMm)
{
    EXPECT_EQ(620, linak_raw_to_mm(0, kBase));
    EXPECT_EQ(1270, linak_raw_to_mm(6500, kBase));
    EXPECT_EQ(1070, linak_raw_to_mm(4500, kBase));
    EXPECT_EQ(621, linak_raw_to_mm(5, kBase));  /* 620.5 rounds up */
    EXPECT_EQ(0u, linak_mm_to_raw(620, kBase));
    EXPECT_EQ(6500u, linak_mm_to_raw(1270, kBase));
    EXPECT_EQ(0u, linak_mm_to_raw(500, kBase));       /* below the base */
    EXPECT_EQ(0xffffu, linak_mm_to_raw(100000, kBase));
}

TEST(LinakUnits, Clamp)
{
    EXPECT_EQ(680, linak_clamp_mm(600, 680, 1200));
    EXPECT_EQ(1200, linak_clamp_mm(1300, 680, 1200));
    EXPECT_EQ(900, linak_clamp_mm(900, 680, 1200));
    EXPECT_EQ(680, linak_clamp_mm(680, 680, 1200));
    EXPECT_EQ(1200, linak_clamp_mm(1200, 680, 1200));
}

TEST(LinakUnits, LiftPercentAtBothLimits)
{
    /* Matter: 0 % = fully open = highest; 100 % = fully closed = lowest */
    EXPECT_EQ(0, linak_mm_to_lift_pct100(1200, 680, 1200));
    EXPECT_EQ(10000, linak_mm_to_lift_pct100(680, 680, 1200));
    EXPECT_EQ(5000, linak_mm_to_lift_pct100(940, 680, 1200));
    EXPECT_EQ(0, linak_mm_to_lift_pct100(1500, 680, 1200));      /* clamped */
    EXPECT_EQ(10000, linak_mm_to_lift_pct100(100, 680, 1200));   /* clamped */
    EXPECT_EQ(1200, linak_lift_pct100_to_mm(0, 680, 1200));
    EXPECT_EQ(680, linak_lift_pct100_to_mm(10000, 680, 1200));
    EXPECT_EQ(940, linak_lift_pct100_to_mm(5000, 680, 1200));
    EXPECT_EQ(680, linak_lift_pct100_to_mm(65535, 680, 1200));   /* clamped */
    EXPECT_EQ(0, linak_mm_to_lift_pct100(900, 900, 900));        /* no span */
}

TEST(LinakUnits, LiftPercentRoundTrip)
{
    for (int mm = 680; mm <= 1200; mm++) {
        const uint16_t p = linak_mm_to_lift_pct100(mm, 680, 1200);
        EXPECT_EQ(mm, linak_lift_pct100_to_mm(p, 680, 1200)) << mm;
    }
}

TEST(LinakUnits, CmAsLux)
{
    EXPECT_EQ(0, linak_cm_to_lux_measured(0));
    EXPECT_EQ(1, linak_cm_to_lux_measured(1));
    EXPECT_EQ(18574, linak_cm_to_lux_measured(72));   /* 10000 * log10(72) + 1 */
    EXPECT_EQ(20001, linak_cm_to_lux_measured(100));
    EXPECT_EQ(21039, linak_cm_to_lux_measured(127));
}

/* ------------------------------------------------------------ mailbox */

TEST(LinakMailbox, StopBeatsTarget)
{
    linak_mailbox_t mb = {};
    int32_t t = 0;
    linak_mailbox_post_target(&mb, 1000);
    linak_mailbox_post_stop(&mb);
    EXPECT_EQ(LINAK_MB_STOP, linak_mailbox_take(&mb, &t));
    EXPECT_EQ(LINAK_MB_NONE, linak_mailbox_take(&mb, &t));  /* earlier target dropped */
}

TEST(LinakMailbox, StopTakenBeforeLaterTarget)
{
    linak_mailbox_t mb = {};
    int32_t t = 0;
    linak_mailbox_post_stop(&mb);
    linak_mailbox_post_target(&mb, 900);
    EXPECT_EQ(LINAK_MB_STOP, linak_mailbox_take(&mb, &t));
    EXPECT_EQ(LINAK_MB_MOVE, linak_mailbox_take(&mb, &t));
    EXPECT_EQ(900, t);
}

TEST(LinakMailbox, NewTargetReplacesOld)
{
    linak_mailbox_t mb = {};
    int32_t t = 0;
    linak_mailbox_post_target(&mb, 800);
    linak_mailbox_post_target(&mb, 1100);
    EXPECT_EQ(LINAK_MB_MOVE, linak_mailbox_take(&mb, &t));
    EXPECT_EQ(1100, t);
    EXPECT_EQ(LINAK_MB_NONE, linak_mailbox_take(&mb, &t));
}

/* ------------------------------------------------------------ move */

TEST(LinakMove, IdleAtInit)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    EXPECT_FALSE(m.running);
    /* Height reports (boot, reconnect, the desk's own buttons) never start a move. */
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_on_height(&m, &c, 3000, 0, 0));
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_on_height(&m, &c, 3200, 300, 100));
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_tick(&m, &c, 5000));
    EXPECT_FALSE(m.running);
}

TEST(LinakMove, StartClampsTarget)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    EXPECT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 6500, true, 3000, 0));
    EXPECT_EQ(c.max_raw, m.target_raw);
    EXPECT_TRUE(m.up);
    linak_move_init(&m);
    EXPECT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 0, true, 3000, 0));
    EXPECT_EQ(c.min_raw, m.target_raw);
    EXPECT_FALSE(m.up);
}

TEST(LinakMove, NoHeightNoMove)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_start(&m, &c, 4000, false, 0, 0));
    EXPECT_FALSE(m.running);
    EXPECT_EQ(LINAK_STOP_NO_HEIGHT, m.last_stop);
}

TEST(LinakMove, AlreadyThere)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_start(&m, &c, 3000, true, 3020, 0));
    EXPECT_FALSE(m.running);
    EXPECT_EQ(LINAK_STOP_ALREADY_THERE, m.last_stop);
}

TEST(LinakMove, StopsWhenReached)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 4000, true, 3000, 0));
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_on_height(&m, &c, 3200, 3800, 500));
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_on_height(&m, &c, 3900, 3800, 2000));
    EXPECT_EQ(LINAK_ACT_STOP, linak_move_on_height(&m, &c, 3960, 1200, 2300));
    EXPECT_FALSE(m.running);
    EXPECT_EQ(LINAK_STOP_REACHED, m.last_stop);
}

TEST(LinakMove, StopsWhenPassedGoingDown)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 2000, true, 4000, 0));
    EXPECT_EQ(LINAK_ACT_STOP, linak_move_on_height(&m, &c, 1900, -3800, 3000));
    EXPECT_EQ(LINAK_STOP_REACHED, m.last_stop);
}

TEST(LinakMove, SpeedZeroAllowedDuringGrace)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 4000, true, 3000, 0));
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_on_height(&m, &c, 3000, 0, 200));
    EXPECT_TRUE(m.running);
}

TEST(LinakMove, StopsWhenStalledAfterGrace)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 4000, true, 3000, 0));
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_on_height(&m, &c, 3300, 3800, 900));
    /* e.g. the desk's collision detection stopped it */
    EXPECT_EQ(LINAK_ACT_STOP, linak_move_on_height(&m, &c, 3350, 0, 1500));
    EXPECT_EQ(LINAK_STOP_STALLED, m.last_stop);
}

TEST(LinakMove, StopsOnWrongSpeedSign)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 4000, true, 3000, 0));
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_on_height(&m, &c, 3000, -500, 300));  /* grace */
    EXPECT_EQ(LINAK_ACT_STOP, linak_move_on_height(&m, &c, 2990, -500, 1200));
    EXPECT_EQ(LINAK_STOP_WRONG_WAY, m.last_stop);
}

TEST(LinakMove, StopsWhenHeightGoesWrongWayEvenInGrace)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 2000, true, 4000, 0));
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_on_height(&m, &c, 4050, 0, 100));
    EXPECT_EQ(LINAK_ACT_STOP, linak_move_on_height(&m, &c, 4150, 0, 200));
    EXPECT_EQ(LINAK_STOP_WRONG_WAY, m.last_stop);
}

TEST(LinakMove, StopsWhenNoNotifyAfterStart)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 4000, true, 3000, 0));
    /* nothing at all: grace (1 s) + notify timeout (1 s) */
    EXPECT_NE(LINAK_ACT_STOP, linak_move_tick(&m, &c, 1999));
    EXPECT_EQ(LINAK_ACT_STOP, linak_move_tick(&m, &c, 2000));
    EXPECT_EQ(LINAK_STOP_NO_NOTIFY, m.last_stop);
}

TEST(LinakMove, StopsWhenNotificationsStop)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 5000, true, 3000, 0));
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_on_height(&m, &c, 3500, 3800, 1500));
    EXPECT_NE(LINAK_ACT_STOP, linak_move_tick(&m, &c, 2499));
    EXPECT_EQ(LINAK_ACT_STOP, linak_move_tick(&m, &c, 2500));
    EXPECT_EQ(LINAK_STOP_NO_NOTIFY, m.last_stop);
}

TEST(LinakMove, StopsOnTotalTimeout)
{
    linak_move_t m;
    linak_move_init(&m);
    linak_move_cfg_t c = Cfg();
    c.move_timeout_ms = 5000;
    ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 5800, true, 600, 0));
    uint16_t h = 600;
    for (uint32_t t = 100; t < 5000; t += 100) {
        h += 10;  /* very slow but steady */
        EXPECT_EQ(LINAK_ACT_NONE, linak_move_on_height(&m, &c, h, 100, t)) << t;
        linak_move_tick(&m, &c, t);
    }
    EXPECT_EQ(LINAK_ACT_STOP, linak_move_tick(&m, &c, 5000));
    EXPECT_EQ(LINAK_STOP_TIMEOUT, m.last_stop);
}

TEST(LinakMove, ResendsTarget)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 5000, true, 3000, 0));
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_tick(&m, &c, 299));
    EXPECT_EQ(LINAK_ACT_SEND_TARGET, linak_move_tick(&m, &c, 300));
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_tick(&m, &c, 400));
    EXPECT_EQ(LINAK_ACT_SEND_TARGET, linak_move_tick(&m, &c, 600));
}

TEST(LinakMove, UserStop)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 5000, true, 3000, 0));
    EXPECT_EQ(LINAK_ACT_STOP, linak_move_stop(&m, 200));
    EXPECT_FALSE(m.running);
    EXPECT_EQ(LINAK_STOP_USER, m.last_stop);
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_tick(&m, &c, 300));
    /* Stop on an idle desk still sends a stop (harmless). */
    EXPECT_EQ(LINAK_ACT_STOP, linak_move_stop(&m, 200));
}

TEST(LinakMove, DisconnectAbandonsAndNeverResumes)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 5000, true, 3000, 0));
    linak_move_disconnected(&m);
    EXPECT_FALSE(m.running);
    EXPECT_EQ(LINAK_STOP_DISCONNECTED, m.last_stop);
    /* after reconnecting, height reports and ticks do nothing */
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_on_height(&m, &c, 3400, 0, 10000));
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_tick(&m, &c, 10300));
    EXPECT_FALSE(m.running);
}

/* A real desk stopped and ignored every target after its target changed in
 * mid-move (recorded 2026-12-30): stop, rest, then start again. */
TEST(LinakMove, NewTargetStopsRestsThenStarts)
{
    for (const uint16_t next : {uint16_t{4500}, uint16_t{1000}}) {  /* same way, other way */
        linak_move_t m;
        linak_move_init(&m);
        const linak_move_cfg_t c = Cfg();
        ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 5000, true, 3000, 0));
        EXPECT_EQ(LINAK_ACT_NONE, linak_move_on_height(&m, &c, 3400, 6210, 1200));
        EXPECT_EQ(LINAK_ACT_STOP, linak_move_start(&m, &c, next, true, 3400, 1300));
        EXPECT_TRUE(m.running);
        EXPECT_EQ(next, m.target_raw);
        /* slowing down: nothing is sent, and it is neither stalled nor the wrong way */
        EXPECT_EQ(LINAK_ACT_NONE, linak_move_on_height(&m, &c, 3480, 4380, 1500));
        EXPECT_EQ(LINAK_ACT_NONE, linak_move_on_height(&m, &c, 3500, 0, 1700));
        EXPECT_EQ(LINAK_ACT_NONE, linak_move_tick(&m, &c, 2099));  /* 600 ms after the last motion */
        EXPECT_EQ(LINAK_ACT_START, linak_move_tick(&m, &c, 2100));
        EXPECT_EQ(next > 3500, m.up);
        EXPECT_EQ(3500, m.start_raw);
        EXPECT_EQ(LINAK_ACT_SEND_TARGET, linak_move_tick(&m, &c, 2400));
    }
}

TEST(LinakMove, NewestTargetWinsDuringTheRest)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 4000, true, 3000, 0));
    EXPECT_EQ(LINAK_ACT_STOP, linak_move_start(&m, &c, 4500, true, 3000, 100));
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_start(&m, &c, 5000, true, 3000, 400));
    EXPECT_EQ(LINAK_ACT_START, linak_move_tick(&m, &c, 700));
    EXPECT_EQ(5000, m.target_raw);
}

TEST(LinakMove, SameTargetAgainChangesNothing)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 5000, true, 3000, 0));
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_start(&m, &c, 5000, true, 3100, 200));
    EXPECT_FALSE(m.waiting);
    EXPECT_EQ(0u, m.start_ms);  /* pressing again does not extend any timeout */
}

TEST(LinakMove, StartRightAfterStopRestsFirst)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 5000, true, 3000, 0));
    linak_move_stop(&m, 1000);
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_start(&m, &c, 4000, true, 3300, 1100));
    EXPECT_TRUE(m.running);
    EXPECT_EQ(LINAK_ACT_START, linak_move_tick(&m, &c, 1600));
}

TEST(LinakMove, StopDuringTheRestCancelsTheStart)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 5000, true, 3000, 0));
    linak_move_start(&m, &c, 4000, true, 3300, 1000);
    EXPECT_EQ(LINAK_ACT_STOP, linak_move_stop(&m, 1200));
    for (uint32_t t = 1200; t < 6000; t += 50) {
        EXPECT_EQ(LINAK_ACT_NONE, linak_move_tick(&m, &c, t));
    }
    EXPECT_FALSE(m.running);
}

TEST(LinakMove, GivesUpWhenTheDeskNeverRests)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    linak_move_on_height(&m, &c, 3000, 3800, 0);  /* somebody holds the desk's own button */
    EXPECT_EQ(LINAK_ACT_NONE, linak_move_start(&m, &c, 5000, true, 3000, 100));
    uint32_t t = 200;
    for (; t < 3100; t += 100) {
        linak_move_on_height(&m, &c, 3000, 3800, t);
        ASSERT_EQ(LINAK_ACT_NONE, linak_move_tick(&m, &c, t));
    }
    EXPECT_EQ(LINAK_ACT_STOP, linak_move_tick(&m, &c, t));
    EXPECT_FALSE(m.running);
}

TEST(LinakMove, EarlyHeightDoesNotCutTheGracePeriod)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 5000, true, 3000, 0));
    linak_move_on_height(&m, &c, 3000, 0, 100);
    EXPECT_NE(LINAK_ACT_STOP, linak_move_tick(&m, &c, 1999));
    EXPECT_EQ(LINAK_ACT_STOP, linak_move_tick(&m, &c, 2000));
}

TEST(LinakMove, NewTargetAlreadyThereStopsRunningMove)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 5000, true, 3000, 0));
    EXPECT_EQ(LINAK_ACT_STOP, linak_move_start(&m, &c, 3400, true, 3400, 1300));
    EXPECT_FALSE(m.running);
}

TEST(LinakMove, TimerWrapAround)
{
    linak_move_t m;
    linak_move_init(&m);
    const linak_move_cfg_t c = Cfg();
    const uint32_t t0 = 0xffffff00u;
    ASSERT_EQ(LINAK_ACT_START, linak_move_start(&m, &c, 5000, true, 3000, t0));
    EXPECT_EQ(LINAK_ACT_SEND_TARGET, linak_move_tick(&m, &c, t0 + 300));  /* wraps */
    EXPECT_TRUE(m.running);
    EXPECT_EQ(LINAK_ACT_STOP, linak_move_tick(&m, &c, t0 + 2000));
    EXPECT_EQ(LINAK_STOP_NO_NOTIFY, m.last_stop);
}

TEST(LinakMove, StopReasonNames)
{
    EXPECT_STREQ("reached", linak_stop_reason_name(LINAK_STOP_REACHED));
    EXPECT_STREQ("disconnected", linak_stop_reason_name(LINAK_STOP_DISCONNECTED));
    EXPECT_STREQ("unknown", linak_stop_reason_name(static_cast<linak_stop_reason_t>(99)));
}
