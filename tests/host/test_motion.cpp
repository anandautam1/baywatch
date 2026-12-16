#include <gtest/gtest.h>

#include <vector>

#include "motion.h"

namespace {

constexpr uint16_t W = 40, H = 30;

motion_config_t Cfg(uint16_t warmup = 0, uint8_t confirm = 1)
{
    motion_config_t c{};
    c.width = W;
    c.height = H;
    c.pixel_threshold = 25;
    c.area_permille = 30;  // 3 %
    c.learn_shift = 3;
    c.warmup_frames = warmup;
    c.confirm_frames = confirm;
    return c;
}

std::vector<uint8_t> Flat(uint8_t v) { return std::vector<uint8_t>(W * H, v); }

// A bright square (a "swimmer") of side n at (x, y) on a flat background.
std::vector<uint8_t> WithSquare(uint8_t bg, int x, int y, int n)
{
    auto f = Flat(bg);
    for (int r = y; r < y + n; r++)
        for (int c = x; c < x + n; c++) f[r * W + c] = 250;
    return f;
}

class MotionTest : public ::testing::Test {
protected:
    motion_detector_t det{};
    motion_result_t r{};
    void Init(const motion_config_t &c) { ASSERT_TRUE(motion_init(&det, &c)); }
    void Feed(const std::vector<uint8_t> &f) { ASSERT_TRUE(motion_update(&det, f.data(), &r)); }
};

TEST_F(MotionTest, RejectsBadConfig)
{
    auto c = Cfg();
    c.width = 0;
    EXPECT_FALSE(motion_init(&det, &c));
    c = Cfg();
    c.width = 200;  // 200*30 > MOTION_MAX_PIXELS
    c.height = 30;
    EXPECT_FALSE(motion_init(&det, &c));
    c = Cfg();
    c.area_permille = 1001;
    EXPECT_FALSE(motion_init(&det, &c));
    c = Cfg();
    c.pixel_threshold = 0;
    EXPECT_FALSE(motion_init(&det, &c));
    c = Cfg();
    c.learn_shift = 8;
    EXPECT_FALSE(motion_init(&det, &c));
    EXPECT_FALSE(motion_init(nullptr, &c));
}

TEST_F(MotionTest, FirstFrameOnlyPrimes)
{
    Init(Cfg());
    Feed(WithSquare(50, 0, 0, 20));
    EXPECT_FALSE(r.motion);
    EXPECT_EQ(det.events, 0u);
}

TEST_F(MotionTest, StillSceneHasNoMotion)
{
    Init(Cfg());
    for (int i = 0; i < 50; i++) Feed(Flat(80));
    EXPECT_FALSE(r.motion);
    EXPECT_EQ(r.changed_pixels, 0u);
    EXPECT_EQ(det.events, 0u);
}

TEST_F(MotionTest, SwimmerTriggersOneEvent)
{
    Init(Cfg());
    Feed(Flat(60));
    Feed(WithSquare(60, 10, 10, 8));  // 64 px = 53 permille
    EXPECT_TRUE(r.motion);
    EXPECT_TRUE(r.new_event);
    EXPECT_EQ(r.changed_pixels, 64u);
    Feed(WithSquare(60, 12, 10, 8));  // still moving: same event
    EXPECT_TRUE(r.motion);
    EXPECT_FALSE(r.new_event);
    EXPECT_EQ(det.events, 1u);
}

TEST_F(MotionTest, SmallChangeBelowAreaThreshold)
{
    Init(Cfg());
    Feed(Flat(60));
    Feed(WithSquare(60, 0, 0, 5));  // 25 px = 20 permille < 30
    EXPECT_FALSE(r.motion);
    EXPECT_EQ(r.changed_permille, 20);
}

TEST_F(MotionTest, BackgroundLearnsStaticChange)
{
    Init(Cfg());
    Feed(Flat(60));
    const auto parked = WithSquare(60, 10, 10, 8);  // a towel left on the beach
    Feed(parked);
    EXPECT_TRUE(r.motion);
    for (int i = 0; i < 60; i++) Feed(parked);
    EXPECT_FALSE(r.motion);
    EXPECT_EQ(det.events, 1u);
}

TEST_F(MotionTest, NewEventAfterCalm)
{
    Init(Cfg());
    Feed(Flat(60));
    Feed(WithSquare(60, 10, 10, 8));
    for (int i = 0; i < 60; i++) Feed(Flat(60));
    EXPECT_FALSE(r.motion);
    Feed(WithSquare(60, 25, 15, 8));
    EXPECT_TRUE(r.new_event);
    EXPECT_EQ(det.events, 2u);
}

TEST_F(MotionTest, GlobalBrightnessShiftIsNotMotion)
{
    // Auto exposure brightens the whole frame: not a swimmer.
    Init(Cfg());
    Feed(Flat(60));
    Feed(Flat(120));
    EXPECT_FALSE(r.motion);
    EXPECT_EQ(r.brightness_shift, 60);
    EXPECT_EQ(r.changed_pixels, 0u);
}

TEST_F(MotionTest, SwimmerSeenThroughBrightnessShift)
{
    Init(Cfg());
    Feed(Flat(60));
    auto f = Flat(90);
    for (int r0 = 0; r0 < 8; r0++)
        for (int c = 0; c < 8; c++) f[r0 * W + c] = 250;
    Feed(f);
    EXPECT_TRUE(r.motion);
    EXPECT_EQ(r.changed_pixels, 64u);
}

TEST_F(MotionTest, WarmupFramesNeverReportMotion)
{
    Init(Cfg(/*warmup=*/3));
    Feed(Flat(20));
    Feed(WithSquare(20, 0, 0, 20));
    Feed(Flat(200));
    Feed(WithSquare(100, 5, 5, 20));  // last warm-up frame becomes background
    EXPECT_FALSE(r.over_threshold);   // a big change during warm-up never triggers
    EXPECT_FALSE(r.motion);
    EXPECT_EQ(det.events, 0u);
    Feed(WithSquare(100, 5, 5, 20));  // unchanged since warm-up: calm
    EXPECT_FALSE(r.motion);
    Feed(WithSquare(100, 20, 5, 10));
    EXPECT_TRUE(r.motion);
    EXPECT_EQ(r.brightness_shift, 0);  // median ignores the moving square
    EXPECT_EQ(r.changed_pixels, 350u + 50u);  // vacated area + newly covered
}

TEST_F(MotionTest, LargeSwimmerDoesNotSkewCompensation)
{
    Init(Cfg());
    Feed(Flat(60));
    // 25x25 = 625 of 1200 px: more than half the frame. The median follows
    // the swimmer, so the rest of the bay counts as changed instead. Either
    // way it is still reported as motion.
    Feed(WithSquare(60, 0, 0, 25));
    EXPECT_TRUE(r.motion);
    EXPECT_EQ(r.changed_pixels, 1200u - 625u);
}

TEST_F(MotionTest, ConfirmFramesFilterOneFrameGlitch)
{
    Init(Cfg(0, /*confirm=*/2));
    Feed(Flat(60));
    Feed(WithSquare(60, 10, 10, 8));  // one-frame glitch
    EXPECT_TRUE(r.over_threshold);    // fast trigger sees it at once...
    EXPECT_FALSE(r.motion);           // ...but it is not an event
    Feed(Flat(60));
    EXPECT_FALSE(r.over_threshold);
    EXPECT_FALSE(r.motion);
    EXPECT_EQ(det.events, 0u);

    Feed(WithSquare(60, 10, 10, 8));
    EXPECT_TRUE(r.over_threshold);
    EXPECT_FALSE(r.motion);
    Feed(WithSquare(60, 14, 10, 8));  // second frame in a row: confirmed
    EXPECT_TRUE(r.over_threshold);
    EXPECT_TRUE(r.motion);
    EXPECT_TRUE(r.new_event);
    EXPECT_EQ(det.events, 1u);
}

TEST(Rgb565, ConvertsPrimariesToLuma)
{
    const uint8_t px[] = {
        0x00, 0x00,  // black
        0xFF, 0xFF,  // white
        0x00, 0xF8,  // red   0xF800, little-endian
        0xE0, 0x07,  // green 0x07E0
        0x1F, 0x00,  // blue  0x001F
    };
    uint8_t g[5];
    motion_rgb565le_to_gray(px, g, 5);
    EXPECT_EQ(g[0], 0);
    EXPECT_GE(g[1], 254);
    EXPECT_NEAR(g[2], 76, 1);   // 0.299 * 255
    EXPECT_NEAR(g[3], 149, 1);  // 0.587 * 255
    EXPECT_NEAR(g[4], 28, 1);   // 0.114 * 255
    EXPECT_GT(g[3], g[2]);
    EXPECT_GT(g[2], g[4]);
}

TEST(BoxFactor, PicksSmallestFactorThatFits)
{
    EXPECT_EQ(motion_box_factor(40, 30), 1);    // QVGA / 8
    EXPECT_EQ(motion_box_factor(80, 60), 1);    // VGA / 8: exactly 4800
    EXPECT_EQ(motion_box_factor(100, 75), 2);   // SVGA / 8 -> 50x37
    EXPECT_EQ(motion_box_factor(128, 96), 2);   // XGA / 8 -> 64x48
    EXPECT_EQ(motion_box_factor(160, 90), 2);   // HD / 8 -> 80x45
    EXPECT_EQ(motion_box_factor(200, 150), 3);  // UXGA / 8 -> 66x50
    EXPECT_EQ(motion_box_factor(0, 10), 0);
    for (uint16_t w : {40, 80, 100, 128, 160, 200}) {
        for (uint16_t h : {30, 60, 75, 90, 96, 128, 150}) {
            const uint8_t k = motion_box_factor(w, h);
            EXPECT_LE((w / k) * (h / k), MOTION_MAX_PIXELS) << w << "x" << h;
        }
    }
}

TEST(BoxFactor, BoxedGrayAveragesAndDropsEdges)
{
    // 5x3 image, k = 2 -> 2x1 output; column 4 and row 2 are dropped.
    // Left box: two white (0xFFFF) + two black -> ~127; right box: all white.
    const uint16_t px[3][5] = {
        {0xFFFF, 0x0000, 0xFFFF, 0xFFFF, 0x0000},
        {0x0000, 0xFFFF, 0xFFFF, 0xFFFF, 0x0000},
        {0x0000, 0x0000, 0x0000, 0x0000, 0x0000},
    };
    uint8_t rgb[3 * 5 * 2];
    for (int y = 0; y < 3; y++) {
        for (int x = 0; x < 5; x++) {
            rgb[2 * (y * 5 + x)] = (uint8_t)(px[y][x] & 0xFF);
            rgb[2 * (y * 5 + x) + 1] = (uint8_t)(px[y][x] >> 8);
        }
    }
    uint8_t g[2] = {0, 0};
    motion_rgb565le_to_gray_boxed(rgb, 5, 3, 2, g);
    EXPECT_NEAR(g[0], 127, 1);
    EXPECT_GE(g[1], 254);
}

TEST(BoxFactor, BoxOfOneMatchesPlainConversion)
{
    uint8_t rgb[8 * 2];
    for (int i = 0; i < 16; i++) rgb[i] = (uint8_t)(i * 37);
    uint8_t a[8], b[8];
    motion_rgb565le_to_gray(rgb, a, 8);
    motion_rgb565le_to_gray_boxed(rgb, 4, 2, 1, b);
    for (int i = 0; i < 8; i++) EXPECT_EQ(a[i], b[i]);
}

TEST(Rgb565, GreenLsbNoiseIsSmall)
{
    // Regression: one LSB of green noise must stay a ~1-level luma change
    // (it was ~150 levels when the bytes were read in the wrong order).
    const uint8_t a[] = {0x10, 0x84};  // 0x8410 mid gray
    const uint8_t b[] = {0x30, 0x84};  // 0x8430: green + 1
    uint8_t ga, gb;
    motion_rgb565le_to_gray(a, &ga, 1);
    motion_rgb565le_to_gray(b, &gb, 1);
    EXPECT_LE(gb - ga, 3);
    EXPECT_GE(gb - ga, 0);
}

}  // namespace

TEST(MeanLuma, AveragesAndRounds)
{
    const uint8_t dark[4] = {10, 10, 11, 11};
    EXPECT_EQ(motion_mean_luma(dark, 4), 11);  // 10.5 rounds up
    std::vector<uint8_t> bright(4800, 200);
    EXPECT_EQ(motion_mean_luma(bright.data(), bright.size()), 200);
    EXPECT_EQ(motion_mean_luma(dark, 0), 0);
    EXPECT_EQ(motion_mean_luma(nullptr, 4), 0);
}
