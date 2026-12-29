#include <vector>
#include <gtest/gtest.h>
#include <logic/grid_sections.h>

using namespace desktop;

namespace
{
constexpr float WIDTH = 320.0f, GAP = 30.0f;
const Grid TILES = Grid::fit(5, WIDTH, {.cell_width = 100.0f, .gap = 10.0f, .picture_ratio = 0.5f, .text_height = 40.0f});
const Grid PHOTOS = Grid::fit(7, WIDTH, {.cell_width = 140.0f, .gap = 10.0f, .picture_ratio = 0.5f, .text_height = 40.0f});
constexpr GridMove MOVES[] = {GridMove::Left, GridMove::Right, GridMove::Up, GridMove::Down, GridMove::PageUp,
    GridMove::PageDown, GridMove::First, GridMove::Last};
}

TEST(GridSections, OneSectionIsLikeAGrid)
{
    const Grid grid = Grid::fit(50, WIDTH, {.cell_width = 100.0f, .gap = 10.0f, .picture_ratio = 0.5f, .text_height = 40.0f});
    const GridSections sections({Grid(), grid}, GAP);
    EXPECT_EQ(sections.count(), grid.count);
    EXPECT_EQ(sections.height(), grid.height());
    for (int position = -1; position < grid.count; ++position)
        for (const GridMove move : MOVES)
            EXPECT_EQ(sections.move(position, move, 250.0f), grid.move(position, move, 250.0f)) << position << " " << int(move);
    for (float top = 0.0f; top < grid.height(); top += 35.0f)
    {
        EXPECT_EQ(sections.between(top, top + 250.0f), grid.between(top, top + 250.0f));
        EXPECT_EQ(sections.toLoad(top, 250.0f, true, 3, 1), grid.toLoad(top, 250.0f, true, 3, 1));
        EXPECT_EQ(sections.toLoad(top, 250.0f, false, 3, 1), grid.toLoad(top, 250.0f, false, 3, 1));
        EXPECT_EQ(sections.topToShow(25, top, 250.0f), grid.topToShow(25, top, 250.0f));
    }
}

TEST(GridSections, NothingInside)
{
    const GridSections sections({Grid(), Grid()}, GAP);
    EXPECT_EQ(sections.count(), 0);
    EXPECT_EQ(sections.height(), 0.0f);
    EXPECT_EQ(sections.move(-1, GridMove::Down, 100.0f), -1);
    EXPECT_EQ(sections.between(0.0f, 100.0f), CellRange());
    EXPECT_TRUE(sections.toLoad(0.0f, 100.0f, true, 2, 2).empty());
}

TEST(GridSections, OneIsBelowTheOther)
{
    ASSERT_EQ(TILES.columns, 3);
    ASSERT_EQ(PHOTOS.columns, 2);
    const GridSections sections({TILES, PHOTOS}, GAP);
    EXPECT_EQ(sections.count(), 12);
    EXPECT_EQ(sections.height(), TILES.height() + GAP + PHOTOS.height());
    EXPECT_EQ(sections.origin(5).y, TILES.height() + GAP + PHOTOS.origin(0).y);
    EXPECT_EQ(sections.gridOf(4), TILES);
    EXPECT_EQ(sections.gridOf(5), PHOTOS);
    EXPECT_EQ(sections.between(0.0f, sections.height()), (CellRange{0, 12}));
    EXPECT_EQ(sections.between(sections.origin(5).y, sections.origin(5).y + 1.0f), (CellRange{5, 7}));
    EXPECT_EQ(sections.toLoad(sections.origin(5).y, 1.0f, true, 1, 1), (std::vector{5, 6, 7, 8, 3, 4}));
    EXPECT_EQ(sections.toLoad(sections.origin(3).y, 1.0f, true, 1, 1), (std::vector{3, 4, 5, 6, 0, 1, 2}));
}

TEST(GridSections, AFrameTouchesCells)
{
    const GridSections sections({TILES, PHOTOS}, GAP);
    const auto place = [&](int position, float x, float y) {
        const model::Point origin = sections.origin(position);
        return model::Point{origin.x + x, origin.y + y};
    };
    EXPECT_EQ(sections.touchedBy(place(4, 5.0f, 5.0f), place(8, 5.0f, 5.0f)), (std::vector{4, 5, 6, 7, 8}));
    EXPECT_EQ(sections.touchedBy(place(9, 5.0f, 5.0f), place(5, 5.0f, 5.0f)), (std::vector{5, 7, 9}));
    EXPECT_EQ(sections.touchedBy(place(6, -5.0f, 5.0f), place(6, 5.0f, 5.0f)), std::vector{6});
    EXPECT_TRUE(sections.touchedBy(place(6, -8.0f, -5.0f), place(6, -2.0f, 500.0f)).empty());
}

TEST(GridSections, KeysGoFromOneToTheOther)
{
    const GridSections sections({TILES, PHOTOS}, GAP);
    const auto move = [&](int position, GridMove where, float page = 100.0f) { return sections.move(position, where, page); };
    EXPECT_EQ(move(3, GridMove::Down), 5);
    EXPECT_EQ(move(5, GridMove::Up), 3);
    EXPECT_EQ(move(6, GridMove::Up), 4);
    EXPECT_EQ(move(1, GridMove::Down), 4);
    EXPECT_EQ(move(7, GridMove::Up), 5);
    EXPECT_EQ(move(4, GridMove::Right), 5);
    EXPECT_EQ(move(5, GridMove::Left), 4);
    EXPECT_EQ(move(0, GridMove::Up), 0);
    EXPECT_EQ(move(11, GridMove::Down), 11);
    EXPECT_EQ(move(8, GridMove::First), 0);
    EXPECT_EQ(move(0, GridMove::Last), 11);
    EXPECT_EQ(move(-1, GridMove::Down), 0);
    EXPECT_EQ(move(-1, GridMove::Last), move(0, GridMove::Last));
    EXPECT_GE(move(0, GridMove::PageDown, 5000.0f), 10);
    EXPECT_LT(move(11, GridMove::PageUp, 5000.0f), 3);
    for (int position = 0; position < 3; ++position)
        EXPECT_GT(move(position, GridMove::PageDown, 1.0f), 2) << "a page is at least one row";
}

TEST(GridSections, AHeadingHasRoomAboveItsGridAndIsShownWithTheFirstRow)
{
    constexpr float HEADING = 20.0f, PAGE = 200.0f;
    const GridSections sections({TILES, {PHOTOS, HEADING}, {PHOTOS, HEADING}}, GAP);
    const float first = TILES.height() + GAP + HEADING, second = first + PHOTOS.height() + GAP + HEADING;
    EXPECT_EQ(sections.origin(5).y, first);
    EXPECT_EQ(sections.origin(12).y, second);
    EXPECT_EQ(sections.height(), second + PHOTOS.height());
    EXPECT_EQ(sections.topToShow(13, sections.height(), PAGE), second - HEADING);
    EXPECT_EQ(sections.topToShow(14, sections.height(), PAGE), sections.origin(14).y);
    EXPECT_EQ(sections.topToShow(12, 0.0f, PAGE), second + PHOTOS.cell_height - PAGE);
    EXPECT_EQ(sections.topToShow(12, sections.height(), PHOTOS.cell_height), second) << "without room for both the photo counts";
    EXPECT_EQ(GridSections({{PHOTOS, HEADING}}, GAP).origin(0).y, HEADING);
}

TEST(GridSections, SmallDaysShareARow)
{
    const GridStyle style{.cell_width = 100.0f, .gap = 10.0f, .picture_ratio = 0.5f, .text_height = 40.0f}; // three columns
    const GridSections sections(denseBlocks({{1, true}, {2, true}, {2, true}, {4, true}, {1, true}, {2, false, true}}, WIDTH, style, 20.0f,
        {.head = 30.0f, .margin = 5.0f}), GAP);
    ASSERT_EQ(sections.count(), 12);
    EXPECT_EQ(sections.topOf(1), sections.topOf(0));
    EXPECT_EQ(sections.leftOf(1), 110.0f);
    EXPECT_GT(sections.topOf(3), sections.origin(2).y) << "the third day has no room in the first row";
    EXPECT_GT(sections.topOf(5), sections.origin(4).y) << "neither has a long one";
    EXPECT_GT(sections.topOf(9), sections.origin(8).y);
    EXPECT_EQ(sections.leftOf(10), 0.0f);
    EXPECT_EQ(sections.widthOf(10), WIDTH) << "the frame is as wide as the gallery";
    EXPECT_EQ(sections.origin(10).x, 5.0f);
    EXPECT_EQ(sections.between(0.0f, 30.0f), (CellRange{0, 3}));
    EXPECT_EQ(sections.move(2, GridMove::Down, 100.0f), 4);
    EXPECT_EQ(sections.move(3, GridMove::Up, 100.0f), 0);
    EXPECT_EQ(sections.touchedBy({150.0f, 0.0f}, {160.0f, 30.0f}), (std::vector<int>{1}));
}
