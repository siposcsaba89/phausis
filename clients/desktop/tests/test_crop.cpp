#include <cmath>
#include <format>
#include <fstream>
#include <gtest/gtest.h>
#include <logic/crop_tool.h>
#include "workspace_support.h"

using namespace desktop;

namespace
{
constexpr model::Size CANVAS{900, 700};

color::Geometry photo(color::Framing framing = {})
{
    return {{6000, 4000}, color::Orientation::Normal, framing};
}

void expectInside(const color::Geometry & geometry, const Frame & frame)
{
    const Eigen::Affine2d to_photo = toWholePhoto(geometry);
    const Eigen::Vector2d size = wholePhoto(geometry).imageSize().cast<double>();
    for (const Eigen::Vector2d share : {Eigen::Vector2d(0, 0), {1, 0}, {0, 1}, {1, 1}})
    {
        const Eigen::Vector2d corner = to_photo * Eigen::Vector2d(frame.corner + share.cwiseProduct(frame.size));
        EXPECT_GE(corner.minCoeff(), -1.0);
        EXPECT_LE((corner - size).maxCoeff(), 1.0);
    }
}

class CropToolTest : public WorkspaceTest
{
protected:
    CropToolTest()
    {
        folder = fs::canonical(fs::temp_directory_path()) / std::format("phausis_crop_{}",
            std::chrono::steady_clock::now().time_since_epoch().count());
        fs::create_directories(folder);
        for (const char * name : {"first.CR2", "second.CR2"})
        {
            std::ofstream(folder / name) << "pixels";
            addPhoto({fs::canonical(folder / name)});
        }
        editor = std::make_unique<Editor>(*workspace, workers, [] {});
        tool = std::make_unique<CropTool>(*editor);
        tool->setCanvas(CANVAS, 10.0f, 10.0f);
        editor->open(folder / "first.CR2");
        settle();
        first = editor->document()->photo();
        tool->start();
    }
    ~CropToolTest() override
    {
        tool.reset();
        editor.reset();
        fs::remove_all(folder);
    }

    void drag(FramePart part, float x, float y)
    {
        const PixelRect frame = tool->frame();
        const model::Point start{frame.x + frame.width * float(part.x + 1) / 2.0f,
                                 frame.y + frame.height * float(part.y + 1) / 2.0f};
        tool->press(start);
        tool->move({start.x + x, start.y + y});
        tool->release();
    }
    color::Framing framing() const
    {
        return editor->shownState()->framing;
    }
    size_t steps() const
    {
        return workspace->find(first)->history().position();
    }

    fs::path folder;
    model::PhotoId first;
    std::unique_ptr<Editor> editor;
    std::unique_ptr<CropTool> tool;
};
}

TEST(CropFrame, StaysInsideTheTurnedPhoto)
{
    for (const float angle : {0.0f, 7.0f, -31.0f, 45.0f})
        for (const int turn : {0, 90})
        {
            const color::Geometry geometry = photo({.crop = {0.3f, 0.2f, 0.4f, 0.5f}, .angle = angle, .turn = turn});
            for (const Eigen::Vector2d way : {Eigen::Vector2d(9000, 200), {-300, -9000}, {-9000, 9000}, {150, -80}})
            {
                expectInside(geometry, moveFrame(geometry, way));
                for (const FramePart part : {FramePart{-1, -1}, {0, -1}, {1, -1}, {-1, 0}, {1, 0}, {-1, 1}, {0, 1}, {1, 1}})
                {
                    expectInside(geometry, resizeFrame(geometry, part, way, std::nullopt, 100.0));
                    const Frame fixed = resizeFrame(geometry, part, way, 1.5, 100.0);
                    expectInside(geometry, fixed);
                    EXPECT_NEAR(fixed.size.x() / fixed.size.y(), 1.5, 0.02);
                }
            }
        }
    const Frame moved = moveFrame(photo({.crop = {0.25f, 0.25f, 0.5f, 0.5f}}), {100.0, -9000.0});
    EXPECT_NEAR(moved.corner.x(), 100.0, 1e-6);
    EXPECT_NEAR(moved.corner.y(), -1000.0, 1e-6);
}

TEST(PicturePlace, AnOldPictureLiesWhereItBelongs)
{
    const color::Geometry cropped = photo({.crop = {0.25f, 0.25f, 0.5f, 0.5f}});
    const ImageView view = viewIn(cropped, {10.0f, 20.0f, 300.0f, 200.0f});
    const PictureOutline cut = outlineOf(photo(), {}, view, true);
    ASSERT_EQ(cut.size(), 4u);
    for (const PicturePoint & point : cut)
    {
        EXPECT_NEAR(point.texture.x, 0.25f + (point.canvas.x - 10.0f) / 600.0f, 1e-5f);
        EXPECT_NEAR(point.texture.y, 0.25f + (point.canvas.y - 20.0f) / 400.0f, 1e-5f);
    }
    const ImageView whole = viewWithSurroundings(photo({.angle = 10.0f}), CANVAS, 10.0f);
    for (const PicturePoint & point : outlineOf(photo(), {}, whole, false))
    {
        EXPECT_GE(std::min(point.canvas.x, point.canvas.y), 9.0f);
        EXPECT_LE(point.canvas.x, 891.0f);
        EXPECT_LE(point.canvas.y, 691.0f);
    }
}

TEST_F(CropToolTest, IsOneStepWithAHistoryOfItsOwn)
{
    drag({1, 1}, -100.0f, -60.0f);
    const color::Crop crop = framing().crop;
    EXPECT_NE(crop, color::Crop());
    editor->set(param::angle, 4.0f);
    tool->remember();
    tool->turn(1);
    EXPECT_EQ(tool->undoSetting(), param::turn);
    tool->undo();
    EXPECT_EQ(framing().turn, 0);
    EXPECT_EQ(tool->undoSetting(), param::angle);
    tool->undo();
    tool->undo();
    tool->undo();
    EXPECT_EQ(framing(), color::Framing());
    EXPECT_TRUE(tool->isOpen());
    tool->redo();
    tool->redo();
    EXPECT_EQ(framing(), (color::Framing{crop, 4.0f, 0}));
    EXPECT_EQ(steps(), 0u);
    tool->stop(true);
    settle();
    EXPECT_EQ(steps(), 1u);
    EXPECT_EQ(framing(), (color::Framing{crop, 4.0f, 0}));

    tool->start();
    tool->reset();
    tool->stop(false);
    settle();
    EXPECT_EQ(framing().crop, crop);
    EXPECT_EQ(steps(), 1u);
}

TEST_F(CropToolTest, AFingerMovesItByAPixelAndNotByResting)
{
    const PixelRect before = tool->frame();
    const model::Point corner{before.x, before.y};
    const auto patch = editor->toolPatch();
    tool->press(corner);
    tool->move({corner.x + 1.0f, corner.y + 1.0f});
    EXPECT_EQ(editor->toolPatch(), patch) << "a mouse has to go further";
    tool->release();
    tool->press(corner);
    tool->takeHold();
    tool->move(corner);
    EXPECT_EQ(editor->toolPatch(), patch);
    tool->move({corner.x + 1.0f, corner.y + 1.0f});
    EXPECT_NE(editor->toolPatch(), patch);
    EXPECT_TRUE(tool->cancelDrag());
    EXPECT_EQ(editor->toolPatch(), patch);
}

TEST_F(CropToolTest, KeepsChangesOfOthers)
{
    drag({-1, 0}, 80.0f, 0.0f);
    apply(*workspace, first, {{{param::exposure, 2.0f}, {param::angle, 3.0f}}}, param::exposure, Actor::Ai, {});
    settle();
    EXPECT_FLOAT_EQ(editor->shownState()->tone.exposure, 2.0f);
    tool->stop(true);
    settle();
    EXPECT_FLOAT_EQ(editor->document()->state()->tone.exposure, 2.0f);
    EXPECT_FLOAT_EQ(framing().angle, 3.0f);
    EXPECT_NE(framing().crop, color::Crop());
}

TEST_F(CropToolTest, AnotherPhotoCommitsTheCrop)
{
    drag({1, 1}, -100.0f, -60.0f);
    const color::Crop crop = framing().crop;
    editor->open(folder / "second.CR2");
    settle();
    EXPECT_NE(editor->document()->photo(), first);
    EXPECT_FALSE(tool->isOpen());
    EXPECT_EQ(steps(), 1u);
    EXPECT_EQ(workspace->find(first)->state()->framing.crop, crop);
}

TEST_F(CropToolTest, TryingRatiosDoesNotShrinkTheFrame)
{
    const auto shape = [&] {
        const model::Size size = editor->document()->imageSize(*editor->shownState());
        return double(size.width) / size.height;
    };
    const double original = shape();
    tool->chooseRatio(CropRatio::Square);
    EXPECT_NEAR(shape(), 1.0, 0.02);
    tool->swapSides();
    tool->chooseRatio(CropRatio::SixteenToNine);
    const double wide = shape();
    tool->swapSides();
    EXPECT_NEAR(shape(), 1.0 / wide, 0.05);
    tool->turn(1);
    EXPECT_NEAR(shape(), wide, 0.05);
    tool->turn(-1);
    tool->chooseRatio(CropRatio::Original);
    EXPECT_NEAR(shape(), original, 1e-9);
    EXPECT_EQ(framing().crop, color::Crop());
}

TEST_F(CropToolTest, ATurnOutsideTheToolIsOneStepEach)
{
    tool->stop(false);
    editor->turn(1);
    editor->turn(1);
    editor->turn(-1);
    settle();
    EXPECT_EQ(framing().turn, 90);
    EXPECT_EQ(steps(), 3u);
}
