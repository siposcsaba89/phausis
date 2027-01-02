#include <cmath>
#include <editor_support.h>
#include <gtest/gtest.h>
#include <logic/gradient_tool.h>

using namespace desktop;

namespace
{
constexpr PixelRect IMAGE{100.0f, 50.0f, 400.0f, 600.0f};

class GradientToolTest : public EditorFolderTest
{
protected:
    GradientToolTest()
    {
        model::PhotoInfo info = photoInfo();
        info.orientation = color::Orientation(6);
        makePhoto("first.CR2", info);
        tool = std::make_unique<GradientTool>(*editor);
        editor->open(folder / "first.CR2");
        settle();
        editor->set(param::crop, color::Crop{0.2f, 0.1f, 0.5f, 0.6f});
        settle();
        tool->start();
        tool->setCanvas(IMAGE, 10.0f);
    }
    void drag(model::Point from, model::Point to)
    {
        EXPECT_TRUE(tool->press(from));
        tool->move({(from.x + to.x) / 2.0f, (from.y + to.y) / 2.0f});
        tool->move(to);
        editor->releaseSlider();
        tool->release();
        settle();
    }
    model::Point handle(size_t index) const
    {
        return tool->marks().at(tool->selected().value()).handles.at(index);
    }
    model::Point turnHandle() const
    {
        return tool->marks().at(tool->selected().value()).turn.value();
    }
    size_t steps() const
    {
        return editor->document()->history().entries().size();
    }

    std::unique_ptr<GradientTool> tool;
};

void expectNear(model::Point a, model::Point b)
{
    EXPECT_NEAR(a.x, b.x, 0.1f);
    EXPECT_NEAR(a.y, b.y, 0.1f);
}
}

TEST_F(GradientToolTest, ShapesAreWhereThePointerWasOnATurnedAndCroppedPhoto)
{
    const size_t before = steps();
    tool->chooseShape(GradientShape::Linear);
    drag({200.0f, 100.0f}, {300.0f, 400.0f});
    expectNear(handle(1), {200.0f, 100.0f});
    expectNear(handle(2), {300.0f, 400.0f});
    drag({300.0f, 400.0f}, {350.0f, 300.0f});
    expectNear(handle(1), {200.0f, 100.0f});
    expectNear(handle(2), {350.0f, 300.0f});
    EXPECT_EQ(steps(), before + 2);

    tool->chooseShape(GradientShape::Radial);
    drag({300.0f, 500.0f}, {380.0f, 540.0f});
    expectNear(handle(0), {300.0f, 500.0f});
    for (const auto & [x, y] : {std::pair(80.0f, 0.0f), {0.0f, 40.0f}})
    {
        bool found = false;
        for (size_t i = 1; i <= 4; ++i)
            found |= std::hypot(std::abs(handle(i).x - 300.0f) - x, std::abs(handle(i).y - 500.0f) - y) < 0.1f;
        EXPECT_TRUE(found) << x;
    }
    const model::Point turn = turnHandle(), arm{turn.x - 300.0f, turn.y - 500.0f};
    const float length = std::hypot(arm.x, arm.y);
    const model::Point turned{300.0f - 0.8f * length, 500.0f + 0.6f * length};
    drag(turn, turned);
    expectNear(turnHandle(), turned);
    tool->chooseShape(GradientShape::Linear);
    EXPECT_FALSE(tool->selected());
    EXPECT_TRUE(tool->dropShape());
    EXPECT_EQ(steps(), before + 4);
}
