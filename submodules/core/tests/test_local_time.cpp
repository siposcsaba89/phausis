#include <core/local_time.h>
#include <earliest_time.h>
#include <gtest/gtest.h>

using namespace std::chrono;
using namespace std::chrono_literals;

namespace
{
constexpr sys_seconds SPRING = sys_days(2026y / March / 29) + 1h, AUTUMN = sys_days(2026y / October / 25) + 1h;

local_seconds inBudapest(sys_seconds time)
{
    return local_seconds(time.time_since_epoch()) + (time >= SPRING && time < AUTUMN ? 2h : 1h);
}
}

TEST(LocalTime, EarliestWhenTheClocksChange)
{
    const auto earliest = [](local_seconds time) { return core::earliestTime(time, inBudapest); };
    const local_days spring(2026y / March / 29), autumn(2026y / October / 25);
    EXPECT_EQ(earliest(spring + 1h + 59min), SPRING - 1min);
    EXPECT_EQ(earliest(spring + 2h + 30min), SPRING) << "the clocks never showed it";
    EXPECT_EQ(earliest(spring + 3h), SPRING);
    EXPECT_EQ(earliest(spring + 12h), sys_days(2026y / March / 29) + 10h);
    EXPECT_EQ(earliest(autumn + 1h + 59min), AUTUMN - 1h - 1min);
    EXPECT_EQ(earliest(autumn + 2h + 30min), AUTUMN - 30min) << "the first of two";
    EXPECT_EQ(earliest(autumn + 3h), AUTUMN + 1h);
    EXPECT_EQ(earliest(local_days(2026y / January / 1)), sys_days(2025y / December / 31) + 23h);
}

TEST(LocalTime, ThereAndBack)
{
    for (const sys_seconds time : {sys_seconds(sys_days(2026y / January / 15) + 12h), sys_seconds(sys_days(2026y / July / 15) + 12h)})
    {
        EXPECT_EQ(core::toSystemTime(core::toFileTime(time)), time);
        const auto local = core::toLocalTime(time);
        ASSERT_TRUE(local);
        EXPECT_EQ(core::fromLocalTime(*local), time);
    }
    EXPECT_LT(abs(core::toSystemTime(std::filesystem::file_time_type::clock::now()) - system_clock::now()), 10s);
}
