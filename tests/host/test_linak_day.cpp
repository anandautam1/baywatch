// The 24-hour log: 10-minute slots, oldest first.
#include <gtest/gtest.h>

#include <string>

#include "linak_day.h"

namespace {
std::string text(const linak_day_t &d)
{
    char out[LINAK_DAY_SLOTS + 1];
    linak_day_text(&d, out);
    return out;
}
void run(linak_day_t &d, linak_day_pos_t pos, uint32_t from, uint32_t to)
{
    for (uint32_t t = from; t < to; t += 10) {
        linak_day_sample(&d, pos, t);
    }
}
}  // namespace

TEST(LinakDay, StartsEmpty)
{
    linak_day_t d;
    linak_day_init(&d, 5);
    EXPECT_EQ(text(d), std::string(144, '-'));
    EXPECT_EQ(d.pos, LINAK_DAY_UNKNOWN);
}

TEST(LinakDay, SlotsAreOldestFirstAndTheLastOneIsNow)
{
    linak_day_t d;
    linak_day_init(&d, 0);
    run(d, LINAK_DAY_LOW, 0, 1200);
    run(d, LINAK_DAY_HIGH, 1200, 1230);
    EXPECT_EQ(text(d), std::string(141, '-') + "sst");
    EXPECT_EQ(d.pos, LINAK_DAY_HIGH);
    EXPECT_EQ(d.since_s, 1200u);
}

TEST(LinakDay, MajorityDecidesASlot)
{
    linak_day_t d;
    linak_day_init(&d, 0);
    run(d, LINAK_DAY_LOW, 0, 200);
    run(d, LINAK_DAY_HIGH, 200, 600);
    EXPECT_EQ(text(d).back(), 't');
}

TEST(LinakDay, GapsShowNoDataAndKeepThePosition)
{
    linak_day_t d;
    linak_day_init(&d, 0);
    run(d, LINAK_DAY_LOW, 0, 600);
    run(d, LINAK_DAY_UNKNOWN, 600, 1800);
    run(d, LINAK_DAY_LOW, 1800, 1810);
    EXPECT_EQ(text(d), std::string(140, '-') + "s--s");
    EXPECT_EQ(d.since_s, 0u);
}

TEST(LinakDay, KeepsOnly24Hours)
{
    linak_day_t d;
    linak_day_init(&d, 0);
    run(d, LINAK_DAY_LOW, 0, 600);
    run(d, LINAK_DAY_HIGH, 600, 144 * 600);
    EXPECT_EQ(text(d), "s" + std::string(143, 't'));
    run(d, LINAK_DAY_HIGH, 144 * 600, 144 * 600 + 10);
    EXPECT_EQ(text(d), std::string(144, 't'));
}

TEST(LinakDay, ALongSilenceEmptiesTheLog)
{
    linak_day_t d;
    linak_day_init(&d, 0);
    run(d, LINAK_DAY_LOW, 0, 6000);
    linak_day_sample(&d, LINAK_DAY_HIGH, 3 * 86400);
    EXPECT_EQ(text(d), std::string(143, '-') + "t");
}
