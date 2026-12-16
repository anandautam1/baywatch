#include <gtest/gtest.h>

#include <cstring>
#include <string>
#include <vector>

#include "lifx.h"
#include "lifx_lights.h"

namespace {

std::vector<uint8_t> Hex(const std::string &s)
{
    std::vector<uint8_t> out;
    for (size_t i = 0; i + 1 < s.size(); i += 2) {
        out.push_back(static_cast<uint8_t>(std::stoi(s.substr(i, 2), nullptr, 16)));
    }
    return out;
}

const uint8_t kTarget[LIFX_TARGET_SIZE] = {0xd0, 0x73, 0xd5, 0x00, 0x00, 0x01, 0, 0};

/* Replies captured from a real LIFX bulb on 2026-12-10 (read-only discovery);
 * MAC replaced by d073d5000001 and the label by "Garage". */
const char kStateService[] =
    "29000014f972b20e"                          /* size 41, protocol, source */
    "d073d50000010000" "4c4946585632" "0100"    /* target, reserved, flags, seq */
    "c8c5879fab5c0100" "0300" "0000"            /* reserved, type 3, reserved */
    "01" "7cdd0000";                            /* service UDP, port 56700 */

std::vector<uint8_t> LightStatePacket()
{
    auto pkt = Hex(
        "58000014f972b20e"
        "d073d50000010000" "4c4946585632" "0107"
        "20656ca0ab5c0100" "6b00" "0000"        /* type 107 */
        "0000" "0000" "ffff" "b80b"             /* hue 0, sat 0, bri max, 3000 K */
        "0000" "ffff");                         /* reserved, power on */
    const char label[LIFX_LABEL_SIZE] = "Garage";  /* zero-padded to 32 */
    pkt.insert(pkt.end(), label, label + LIFX_LABEL_SIZE);
    pkt.insert(pkt.end(), 8, 0);                /* reserved */
    return pkt;
}

}  // namespace

TEST(Lifx, GetServiceMatchesWhatABulbAnswered)
{
    /* The exact bytes that got 9 bulbs to answer, sent from Python. */
    const auto want = Hex(
        "24000034f972b20e0000000000000000000000000000010000000000000000000200"
        "0000");
    uint8_t buf[LIFX_MAX_PACKET];
    const size_t n = lifx_get_service(buf, sizeof(buf), 0x0eb272f9, 0);
    ASSERT_EQ(n, want.size());
    EXPECT_EQ(std::vector<uint8_t>(buf, buf + n), want);
}

TEST(Lifx, ParsesRealStateService)
{
    auto pkt = Hex(kStateService);
    ASSERT_EQ(pkt.size(), 41u);
    lifx_header_t h;
    const uint8_t *payload;
    size_t plen;
    ASSERT_TRUE(lifx_parse(pkt.data(), pkt.size(), &h, &payload, &plen));
    EXPECT_EQ(h.type, LIFX_STATE_SERVICE);
    EXPECT_EQ(h.source, 0x0eb272f9u);
    EXPECT_EQ(0, memcmp(h.target, kTarget, LIFX_TARGET_SIZE));
    EXPECT_FALSE(h.tagged);
    uint8_t service = 0;
    uint32_t port = 0;
    ASSERT_TRUE(lifx_parse_state_service(payload, plen, &service, &port));
    EXPECT_EQ(service, LIFX_SERVICE_UDP);
    EXPECT_EQ(port, 56700u);
}

TEST(Lifx, ParsesRealLightState)
{
    const auto pkt = LightStatePacket();
    ASSERT_EQ(pkt.size(), 88u);
    lifx_header_t h;
    const uint8_t *payload;
    size_t plen;
    ASSERT_TRUE(lifx_parse(pkt.data(), pkt.size(), &h, &payload, &plen));
    EXPECT_EQ(h.type, LIFX_LIGHT_STATE);
    EXPECT_EQ(h.sequence, 7);
    ASSERT_EQ(plen, 52u);
    lifx_light_state_t st;
    ASSERT_TRUE(lifx_parse_light_state(payload, plen, &st));
    EXPECT_TRUE(st.power);
    EXPECT_STREQ(st.label, "Garage");
    EXPECT_EQ(st.color.brightness, 0xFFFF);
    EXPECT_EQ(st.color.kelvin, 3000);
    EXPECT_EQ(lifx_brightness_percent(st.color.brightness), 100);
}

TEST(Lifx, RejectsBrokenPackets)
{
    auto pkt = Hex(kStateService);
    lifx_header_t h;
    EXPECT_FALSE(lifx_parse(pkt.data(), 20, &h, nullptr, nullptr));  // too short
    EXPECT_FALSE(lifx_parse(pkt.data(), pkt.size() - 1, &h, nullptr, nullptr));  // size > len
    auto bad = pkt;
    bad[2] = 0x01;  // protocol 1025
    EXPECT_FALSE(lifx_parse(bad.data(), bad.size(), &h, nullptr, nullptr));
    lifx_light_state_t st;
    EXPECT_FALSE(lifx_parse_light_state(pkt.data() + 36, 10, &st));
}

TEST(Lifx, SetPowerPacket)
{
    uint8_t buf[LIFX_MAX_PACKET];
    const size_t n = lifx_light_set_power(buf, sizeof(buf), kTarget, 42, 9, true, 1000);
    ASSERT_EQ(n, 42u);
    lifx_header_t h;
    const uint8_t *p;
    size_t plen;
    ASSERT_TRUE(lifx_parse(buf, n, &h, &p, &plen));
    EXPECT_EQ(h.type, LIFX_LIGHT_SET_POWER);
    EXPECT_FALSE(h.tagged);
    EXPECT_EQ(buf[22], 0x02);  // ack_required
    EXPECT_EQ(h.sequence, 9);
    EXPECT_EQ(std::vector<uint8_t>(p, p + plen), Hex("ffffe8030000"));  // on, 1000 ms
    lifx_light_set_power(buf, sizeof(buf), kTarget, 42, 9, false, 0);
    EXPECT_EQ(buf[36], 0);
    EXPECT_EQ(buf[37], 0);
}

TEST(Lifx, SetColorPacket)
{
    uint8_t buf[LIFX_MAX_PACKET];
    const lifx_hsbk_t c = {0x1234, 0, lifx_brightness_from_percent(50), 3000};
    const size_t n = lifx_light_set_color(buf, sizeof(buf), kTarget, 1, 2, &c, 500);
    ASSERT_EQ(n, 49u);
    EXPECT_EQ(std::vector<uint8_t>(buf + 36, buf + 49), Hex("00341200000080b80bf4010000"));
}

TEST(Lifx, BuildRefusesSmallBuffer)
{
    uint8_t buf[40];
    const lifx_hsbk_t c = {0, 0, 0, 3500};
    EXPECT_EQ(lifx_light_set_color(buf, sizeof(buf), kTarget, 1, 2, &c, 0), 0u);
    EXPECT_EQ(lifx_light_get(buf, sizeof(buf), nullptr, 1, 2), 0u);
}

TEST(Lifx, BrightnessPercentRoundTrips)
{
    for (int p = 0; p <= 100; p++) {
        EXPECT_EQ(lifx_brightness_percent(lifx_brightness_from_percent(p)), p);
    }
    EXPECT_EQ(lifx_brightness_from_percent(0), 0);
    EXPECT_EQ(lifx_brightness_from_percent(100), 0xFFFF);
}

TEST(Lifx, TargetIdRoundTrips)
{
    char id[13];
    lifx_target_to_id(kTarget, id);
    EXPECT_STREQ(id, "d073d5000001");
    uint8_t t[LIFX_TARGET_SIZE];
    ASSERT_TRUE(lifx_target_from_id("D073D5000001", t));
    EXPECT_EQ(0, memcmp(t, kTarget, LIFX_TARGET_SIZE));
    EXPECT_FALSE(lifx_target_from_id("d073d500000", t));   // too short
    EXPECT_FALSE(lifx_target_from_id("d073d500000g", t));  // not hex
}

class RoutineTest : public ::testing::Test {
protected:
    lifx_registry_t reg{};
    lifx_routine_t rt{};
    lifx_routine_cfg_t cfg{true, false, 60, 120};

    int Add(uint8_t last, bool on, bool picked, int64_t now = 0)
    {
        uint8_t t[LIFX_TARGET_SIZE] = {0xd0, 0x73, 0xd5, 0, 0, last, 0, 0};
        const int i = lifx_registry_upsert(&reg, t, 0x0a000001, LIFX_PORT, now);
        reg.light[i].have_state = true;
        reg.light[i].state.power = on;
        reg.light[i].in_routine = picked;
        return i;
    }
};

TEST_F(RoutineTest, RegistryUpsertsByTargetAndFills)
{
    const int a = Add(1, false, false);
    EXPECT_EQ(Add(1, true, false, 500), a);  // same light: updated, not added
    EXPECT_EQ(reg.count, 1u);
    EXPECT_EQ(reg.light[a].last_seen_ms, 500);
    for (int i = 2; i <= LIFX_MAX_LIGHTS; i++) {
        Add(static_cast<uint8_t>(i), false, false);
    }
    uint8_t extra[LIFX_TARGET_SIZE] = {0xd0, 0x73, 0xd5, 0, 1, 0, 0, 0};
    EXPECT_EQ(lifx_registry_upsert(&reg, extra, 1, 1, 0), -1);
    EXPECT_TRUE(lifx_light_online(&reg.light[a], 500 + LIFX_OFFLINE_MS - 1));
    EXPECT_FALSE(lifx_light_online(&reg.light[a], 500 + LIFX_OFFLINE_MS));
}

TEST_F(RoutineTest, MotionSwitchesOnPickedLightsThatAreOff)
{
    const int off_picked = Add(1, false, true);
    const int on_picked = Add(2, true, true);    // someone switched it on: leave it
    const int off_other = Add(3, false, false);  // not picked
    EXPECT_EQ(lifx_routine_motion(&rt, &cfg, &reg, 1000, 200), 1u);
    EXPECT_TRUE(reg.light[off_picked].routine_on);
    EXPECT_FALSE(reg.light[on_picked].routine_on);
    EXPECT_FALSE(reg.light[off_other].routine_on);
    EXPECT_TRUE(rt.active);
}

TEST_F(RoutineTest, OffAfterQuietAndMotionExtends)
{
    Add(1, false, true);
    ASSERT_EQ(lifx_routine_motion(&rt, &cfg, &reg, 0, 0), 1u);
    EXPECT_FALSE(lifx_routine_tick(&rt, &cfg, 100000));
    EXPECT_EQ(lifx_routine_motion(&rt, &cfg, &reg, 100000, 0), 0u);  // extends only
    EXPECT_FALSE(lifx_routine_tick(&rt, &cfg, 219999));
    EXPECT_TRUE(lifx_routine_tick(&rt, &cfg, 220000));  // 120 s after last motion
    EXPECT_FALSE(rt.active);
    EXPECT_FALSE(lifx_routine_tick(&rt, &cfg, 230000));  // only once
}

TEST_F(RoutineTest, OnlyDarkAndDisabled)
{
    Add(1, false, true);
    cfg.only_dark = true;
    EXPECT_EQ(lifx_routine_motion(&rt, &cfg, &reg, 0, 60), 0u);  // not darker than 60
    EXPECT_EQ(lifx_routine_motion(&rt, &cfg, &reg, 0, 59), 1u);
    cfg.enabled = false;
    EXPECT_TRUE(lifx_routine_tick(&rt, &cfg, 1));  // disabling switches ours off
    EXPECT_EQ(lifx_routine_motion(&rt, &cfg, &reg, 2, 0), 0u);
}

TEST_F(RoutineTest, OfflineOrUnknownLightsAreSkipped)
{
    const int i = Add(1, false, true, 0);
    reg.light[i].have_state = false;
    EXPECT_EQ(lifx_routine_motion(&rt, &cfg, &reg, 0, 0), 0u);
    reg.light[i].have_state = true;
    EXPECT_EQ(lifx_routine_motion(&rt, &cfg, &reg, LIFX_OFFLINE_MS, 0), 0u);
    EXPECT_FALSE(rt.active);
}
