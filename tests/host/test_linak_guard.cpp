// The Stop guard: a move sent before a Stop never runs after it.
#include <gtest/gtest.h>

#include "linak_guard.h"

TEST(LinakGuard, MoveSentBeforeStopIsRefused)
{
    linak_guard_t g = {};
    EXPECT_TRUE(linak_guard_move_ok(&g, 7, 1));
    linak_guard_stop(&g, 7, 2);
    EXPECT_FALSE(linak_guard_move_ok(&g, 7, 1));
    EXPECT_FALSE(linak_guard_move_ok(&g, 7, 2));
    EXPECT_TRUE(linak_guard_move_ok(&g, 7, 3));
}

TEST(LinakGuard, StopsArrivingOutOfOrderKeepTheNewest)
{
    linak_guard_t g = {};
    linak_guard_stop(&g, 7, 9);
    linak_guard_stop(&g, 7, 4);
    EXPECT_FALSE(linak_guard_move_ok(&g, 7, 8));
}

TEST(LinakGuard, OtherClientsAndUnnumberedMovesPass)
{
    linak_guard_t g = {};
    linak_guard_stop(&g, 7, 100);
    linak_guard_stop(&g, 0, 100);
    EXPECT_TRUE(linak_guard_move_ok(&g, 8, 1));
    EXPECT_TRUE(linak_guard_move_ok(&g, 0, 0));
}

TEST(LinakGuard, ForgetsTheLeastRecentlyUsedClient)
{
    linak_guard_t g = {};
    for (uint32_t c = 1; c <= LINAK_GUARD_CLIENTS; c++) {
        linak_guard_stop(&g, c, 5);
    }
    linak_guard_stop(&g, 1, 6);  // 1 is recent again, 2 is now the oldest
    linak_guard_stop(&g, 99, 5);
    EXPECT_FALSE(linak_guard_move_ok(&g, 99, 4));
    EXPECT_FALSE(linak_guard_move_ok(&g, 1, 4));
    EXPECT_FALSE(linak_guard_move_ok(&g, 3, 4));
    EXPECT_TRUE(linak_guard_move_ok(&g, 2, 4));
}
