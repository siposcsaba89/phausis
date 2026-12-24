#include <gtest/gtest.h>
#include <logic/section_order.h>
#include "text_support.h"

using namespace desktop;

namespace
{
const SectionOrder STANDARD{"profile", "light", "curve", "colour", "more"};
}

TEST(SectionOrder, KeepsEverySectionOnceAndTheEndsInPlace)
{
    EXPECT_EQ(arrangeSections(STANDARD, {}), STANDARD);
    EXPECT_EQ(arrangeSections(STANDARD, {"more", "colour", "gone", "light", "colour", "profile"}),
        (SectionOrder{"profile", "colour", "light", "curve", "more"}));
}

TEST(SectionOrder, TheMenuMovesOnlyBetweenTheEnds)
{
    SectionOrder saved;
    const auto menu = [&](std::string_view id) {
        return sectionMenu(ENGLISH, STANDARD, saved, id, [&](SectionOrder order) { saved = std::move(order); });
    };
    for (const char * id : {"profile", "more", "gone", ""})
        EXPECT_TRUE(menu(id).empty()) << id;
    EXPECT_FALSE(menu("light")[0].is_enabled);
    EXPECT_FALSE(menu("colour")[1].is_enabled);
    EXPECT_FALSE(menu("curve")[2].is_enabled);
    menu("curve")[0].action();
    EXPECT_EQ(saved, (SectionOrder{"profile", "curve", "light", "colour", "more"}));
    menu("curve")[2].action();
    EXPECT_TRUE(saved.empty());
}
