#include <cmath>
#include <gtest/gtest.h>
#include <logic/overview_map.h>

using namespace desktop;

TEST(OverviewMap, MovesTheViewAndHidesWhenThePhotoFits)
{
    View view;
    view.setPhoto({6000, 4000});
    view.setCanvas({1200, 800});
    int changes = 0;
    OverviewMap map(view, [&] { ++changes; });
    EXPECT_FALSE(map.place());
    view.zoomTo(1.0, {600.0f, 400.0f});
    while (view.isMoving())
        view.animate(40.0);
    const PixelRect place = *map.place();
    EXPECT_FLOAT_EQ(place.width, 200.0f);
    EXPECT_NEAR(place.width / place.height, 1.5f, 0.01f);
    EXPECT_NEAR(map.frame().width, 40.0f, 1.0f);
    EXPECT_FALSE(map.press({place.x - 5.0f, place.y}));

    ASSERT_TRUE(map.press({place.x + place.width * 0.25f, place.y + place.height * 0.25f}));
    const auto middle = [&] { return view.region().x + view.region().width * 0.5f; };
    EXPECT_NEAR(middle(), 0.25f, 0.002f);
    map.move({place.x - 100.0f, place.y - 100.0f});
    EXPECT_EQ(view.region().x, 0.0f);
    map.release();
    EXPECT_FALSE(map.isDragging());
    EXPECT_EQ(changes, 3);

    const PixelRect frame = map.frame();
    ASSERT_TRUE(map.press({frame.x + 2.0f, frame.y + 2.0f}));
    EXPECT_NEAR(view.region().x, 0.0f, 0.005f);
    EXPECT_TRUE(map.cancelDrag());
    map.turnOn(false);
    EXPECT_FALSE(map.place());
}

TEST(View, APhotoWithFewerPixelsIsNotSmallerThanTheWindow)
{
    desktop::View view;
    view.setCanvas({1200, 800});
    view.setPhoto({4000, 6000});
    view.zoomBy(1.2, {600.0f, 400.0f});
    for (int i = 0; i < 100; ++i)
        view.animate(20.0);
    view.setPhotoSize({3000, 2000});
    EXPECT_EQ(view.place({}).width, 1200);
}
