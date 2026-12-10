#include <gtest/gtest.h>

#include <set>
#include <vector>

#include "m5cam_board.h"

namespace {

std::vector<int> Pins(const m5cam_pinmap_t &m)
{
    std::vector<int> p = {m.pwdn, m.reset, m.xclk, m.sda, m.scl, m.vsync, m.href, m.pclk};
    p.insert(p.end(), m.d, m.d + 8);
    return p;
}

TEST(PinMaps, NoPinUsedTwice)
{
    for (size_t i = 0; i < m5cam_pinmap_count; i++) {
        std::set<int> seen;
        for (int pin : Pins(m5cam_pinmaps[i])) {
            if (pin < 0) continue;
            EXPECT_TRUE(seen.insert(pin).second) << m5cam_pinmaps[i].name << " reuses GPIO " << pin;
        }
    }
}

TEST(PinMaps, PinsAreValidEsp32Gpios)
{
    const std::set<int> flash = {6, 7, 8, 9, 10, 11};  // SPI flash
    for (size_t i = 0; i < m5cam_pinmap_count; i++) {
        const auto &m = m5cam_pinmaps[i];
        for (int pin : Pins(m)) {
            if (pin < 0) continue;
            EXPECT_LE(pin, 39) << m.name;
            EXPECT_EQ(flash.count(pin), 0u) << m.name << " uses flash GPIO " << pin;
        }
        // GPIO 34-39 are input only: fine for data/sync, never for outputs.
        for (int out : {m.xclk, m.reset, m.pwdn, m.sda, m.scl}) {
            if (out >= 0) {
                EXPECT_LT(out, 34) << m.name;
            }
        }
    }
}

TEST(PinMaps, PsramMapsAvoidGpio16And17)
{
    for (size_t i = 0; i < m5cam_pinmap_count; i++) {
        const auto &m = m5cam_pinmaps[i];
        bool uses_16_17 = false;
        for (int pin : Pins(m)) uses_16_17 |= (pin == 16 || pin == 17);
        EXPECT_EQ(uses_16_17, m.needs_no_psram) << m.name;
    }
}

TEST(PinMaps, WithoutPsramTriesAllNoPsramMapsFirst)
{
    const m5cam_pinmap_t *c[8];
    const size_t n = m5cam_board_candidates(false, c, 8);
    ASSERT_EQ(n, m5cam_pinmap_count);
    bool seen_psram_map = false;
    for (size_t i = 0; i < n; i++) {
        if (!c[i]->needs_no_psram) {
            seen_psram_map = true;
        } else {
            EXPECT_FALSE(seen_psram_map) << "no-PSRAM map after a PSRAM map";
        }
    }
}

TEST(PinMaps, WithPsramSkipsGpio17Maps)
{
    const m5cam_pinmap_t *c[8];
    const size_t n = m5cam_board_candidates(true, c, 8);
    ASSERT_GT(n, 0u);
    for (size_t i = 0; i < n; i++) EXPECT_FALSE(c[i]->needs_no_psram) << c[i]->name;
}

TEST(PinMaps, RespectsMax)
{
    const m5cam_pinmap_t *c[1];
    EXPECT_EQ(m5cam_board_candidates(false, c, 1), 1u);
}

}  // namespace
