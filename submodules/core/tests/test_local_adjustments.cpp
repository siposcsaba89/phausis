#include <cmath>
#include <numbers>
#include <core/command_list.h>
#include <core/local_adjustments.h>
#include <core/photo_changes.h>
#include <core/presets.h>
#include <workspace_support.h>

namespace
{
const Eigen::Vector2i SENSOR{6000, 4000};
const model::LinearShape LINE{{0.2f, 0.1f}, {0.3f, 0.8f}};
const model::RadialShape ELLIPSE{{0.25f, 0.6f}, 0.2f, 0.1f, 20.0f};

bool isInside(const model::LocalAdjustment & adjustment, Eigen::Vector2d pixel)
{
    const auto & shape = std::get<model::RadialShape>(adjustment.shape);
    const double angle = shape.angle * std::numbers::pi / 180.0;
    const Eigen::Vector2d offset = pixel - Eigen::Vector2d(shape.centre.x * SENSOR.x(), shape.centre.y * SENSOR.y());
    const double x = offset.dot(Eigen::Vector2d(std::cos(angle), std::sin(angle))) / (shape.radius_x * SENSOR.x());
    const double y = offset.dot(Eigen::Vector2d(-std::sin(angle), std::cos(angle))) / (shape.radius_y * SENSOR.x());
    return x * x + y * y < 1.0;
}

class LocalAdjustments : public WorkspaceTest
{
protected:
    const model::LocalAdjustments & adjustments(const model::PhotoId & photo = A)
    {
        return loaded(photo).state()->local_adjustments;
    }
    std::optional<ErrorCode> add(model::LocalAdjustment adjustment, std::optional<uint64_t> revision = {})
    {
        Outcome outcome;
        core::addLocalAdjustment(*workspace, A, revision, adjustment, Actor::User, outcome.done());
        settle();
        return outcome.succeeded() ? std::nullopt : std::optional(outcome.error());
    }
    std::optional<ErrorCode> change(size_t index, core::LocalAdjustmentChange change, std::optional<uint64_t> revision = {})
    {
        Outcome outcome;
        core::changeLocalAdjustment(*workspace, A, revision, index, change, Actor::User, outcome.done());
        settle();
        return outcome.succeeded() ? std::nullopt : std::optional(outcome.error());
    }
    void set(const model::EditPatch & patch)
    {
        core::apply(*workspace, A, patch, Operation::SetSeveral, Actor::User, nullptr);
        settle();
    }
};
}

TEST(LocalAdjustmentPlaces, AnEllipseCoversTheSamePlacesWithEveryOrientation)
{
    for (int orientation = 1; orientation <= 8; ++orientation)
    {
        const color::Geometry geometry{SENSOR, color::Orientation(orientation), {{0.1f, 0.2f, 0.7f, 0.6f}, 7.0f, 90}};
        const model::LocalAdjustment on_sensor{ELLIPSE, {}}, on_image = core::onImage(on_sensor, geometry);
        const auto & shape = std::get<model::RadialShape>(on_image.shape);
        const Eigen::Vector2d size = geometry.imageSize().cast<double>();
        for (int i = 0; i < 400; ++i)
        {
            const Eigen::Vector2d pixel{300.0 * (i % 20) + 11.0, 200.0 * (i / 20) + 7.0};
            const Eigen::Vector2d offset = geometry.imagePixelsToSensor().inverse() * pixel -
                Eigen::Vector2d(shape.centre.x, shape.centre.y).cwiseProduct(size);
            const double angle = shape.angle * std::numbers::pi / 180.0;
            const double x = offset.dot(Eigen::Vector2d(std::cos(angle), std::sin(angle))) / (shape.radius_x * SENSOR.x());
            const double y = offset.dot(Eigen::Vector2d(-std::sin(angle), std::cos(angle))) / (shape.radius_y * SENSOR.x());
            ASSERT_EQ(x * x + y * y < 1.0, isInside(on_sensor, pixel)) << orientation << ": " << pixel.transpose();
        }
        const auto back = std::get<model::RadialShape>(core::onSensor(on_image, geometry).shape);
        EXPECT_NEAR(back.centre.x, ELLIPSE.centre.x, 1e-5f);
        EXPECT_NEAR(back.centre.y, ELLIPSE.centre.y, 1e-5f);
        EXPECT_NEAR(back.angle, ELLIPSE.angle, 1e-3f);
    }
}

TEST_F(LocalAdjustments, AChangeLeavesTheRestExactlyAsItWas)
{
    set({{{param::crop, color::Crop{0.5f, 0.5f, 0.5f, 0.5f}}, {param::turn, "180"}, {param::angle, 3.0f}}});
    EXPECT_FALSE(add({LINE, {.exposure = -1.0f}}));
    EXPECT_FALSE(add({ELLIPSE, {.shadows = 20.0f}}));
    const model::LocalAdjustments before = adjustments();
    EXPECT_NE(std::get<model::LinearShape>(before[0].shape), LINE);
    EXPECT_FALSE(change(0, {.settings = {{param::contrast, 5.0f}}}));
    EXPECT_FALSE(change(1, {.radius_x = 0.3f, .outside = true}));
    model::LocalAdjustments expected = before;
    expected[0].settings.contrast = 5.0f;
    std::get<model::RadialShape>(expected[1].shape).radius_x = 0.3f;
    std::get<model::RadialShape>(expected[1].shape).outside = true;
    EXPECT_EQ(adjustments(), expected);
    EXPECT_FALSE(change(0, {.end = model::Point{0.5f, 0.5f}}));
    EXPECT_EQ(std::get<model::LinearShape>(adjustments()[0].shape).start, std::get<model::LinearShape>(before[0].shape).start);
}

TEST_F(LocalAdjustments, LimitsAndStaleNumbersAreRefused)
{
    const uint64_t empty = loaded(A).revision();
    EXPECT_FALSE(add({LINE, {}}));
    EXPECT_EQ(change(0, {.start = model::Point{}}, empty), ErrorCode::StaleRevision);
    EXPECT_EQ(change(1, {}), ErrorCode::NotFound);
    EXPECT_EQ(change(0, {.feather = 0.5f}), ErrorCode::InvalidValue);
    EXPECT_EQ(change(0, {.settings = {{param::exposure, 4.5f}}}), ErrorCode::InvalidValue);
    EXPECT_EQ(change(0, {.end = LINE.start}), ErrorCode::InvalidValue);
    EXPECT_EQ(add({model::LinearShape{{0.0f, 0.0f}, {0.0f, 2.5f}}, {}}), ErrorCode::InvalidValue);
    EXPECT_EQ(add({model::RadialShape{{0.5f, 0.5f}, 0.0f, 0.1f}, {}}), ErrorCode::InvalidValue);
    EXPECT_EQ(add({model::RadialShape{{0.5f, NAN}, 0.1f, 0.1f}, {}}), ErrorCode::InvalidValue);
    EXPECT_EQ(adjustments(), (model::LocalAdjustments{{LINE, {}}}));
    set({{{param::local_adjustments, model::LocalAdjustments(model::LocalAdjustment::MAX_COUNT, {LINE, {}})}}});
    EXPECT_EQ(add({LINE, {}}), ErrorCode::InvalidValue);
}

TEST_F(LocalAdjustments, AShapeNeedsExactlyItsOwnFields)
{
    using core::Value;
    const auto set_list = [&](Value::Object gradient) {
        std::optional<bool> worked;
        core::run(*workspace, "set_params", {{"photo", core::toUtf8(A.path)}, {"params", Value::Object{{"local_adjustments", Value::List{gradient}}}}},
            Actor::Ai, [&](const model::Result<Value> & result) { worked = result.has_value(); });
        settle();
        return worked.value();
    };
    const Value::Object line{{"shape", "linear"}, {"start_x", 0}, {"start_y", 0}, {"end_x", 0}, {"end_y", 1}, {"exposure", -1}};
    EXPECT_TRUE(set_list(line));
    Value::Object missing = line, mixed = line;
    missing.erase(missing.begin() + 1);
    mixed.push_back({"radius_x", 0.1});
    EXPECT_FALSE(set_list(missing));
    EXPECT_FALSE(set_list(mixed));
    EXPECT_EQ(adjustments().size(), 1u);
}

TEST_F(LocalAdjustments, CopiesKeepTheirPlaceInTheUprightPicture)
{
    source->photos[B].orientation = color::Orientation::Rotate90;
    source->photos[C].metadata.model = "Canon EOS R5";
    EXPECT_FALSE(add({model::LinearShape{{0.5f, 0.0f}, {0.5f, 0.4f}}, {.exposure = -1.0f}}));
    EXPECT_FALSE(add({model::RadialShape{{0.25f, 0.1f}, 0.1f, 0.1f}, {}}));
    for (const model::PhotoId & photo : {B, C})
    {
        Outcome outcome;
        core::copySettings(*workspace, A, photo, {param::local_adjustments}, Actor::User, outcome.done());
        settle();
        EXPECT_TRUE(outcome.succeeded());
    }
    EXPECT_EQ(adjustments(C), adjustments(A));
    const color::Geometry upright = loaded(B).geometry();
    const auto line = std::get<model::LinearShape>(core::onImage(adjustments(B)[0], upright).shape);
    EXPECT_NEAR(line.start.x, 0.5f, 1e-5f);
    EXPECT_NEAR(line.start.y, 0.0f, 1e-5f);
    EXPECT_NEAR(line.end.y, 0.4f, 1e-5f);
    const auto circle = std::get<model::RadialShape>(adjustments(B)[1].shape);
    EXPECT_EQ(circle.radius_x, circle.radius_y);
    EXPECT_FALSE(core::usualPresetSettings().contains(param::local_adjustments));
}

TEST_F(LocalAdjustments, AFinishedDragChangesOnlyItsOwnGradient)
{
    EXPECT_FALSE(add({LINE, {}}));
    EXPECT_FALSE(add({ELLIPSE, {}}));
    const auto session = std::make_shared<core::EditSession>(
        workspace->begin(A, Operation::ChangeLocalAdjustment, Actor::User).value());
    model::LocalAdjustments dragged = adjustments();
    dragged[0].settings.exposure = -2.0f;
    ASSERT_TRUE(session->set(param::local_adjustments, dragged));
    EXPECT_FALSE(change(1, {.feather = 0.9f}));
    Outcome outcome;
    core::commitLocalAdjustment(*workspace, session, 0, outcome.done());
    settle();
    EXPECT_TRUE(outcome.succeeded());
    EXPECT_EQ(adjustments()[0].settings.exposure, -2.0f);
    EXPECT_EQ(std::get<model::RadialShape>(adjustments()[1].shape).feather, 0.9f);
}

TEST_F(LocalAdjustments, AFinishedDragKeepsWhatWasAddedOrRemovedMeanwhile)
{
    EXPECT_FALSE(add({LINE, {}}));
    const auto drag = [&] {
        auto session = std::make_shared<core::EditSession>(workspace->begin(A, Operation::ChangeLocalAdjustment, Actor::User).value());
        model::LocalAdjustments dragged = adjustments();
        dragged[0].settings.exposure -= 1.0f;
        EXPECT_TRUE(session->set(param::local_adjustments, dragged));
        return session;
    };
    const auto first = drag();
    EXPECT_FALSE(add({ELLIPSE, {}}));
    Outcome added;
    core::commitLocalAdjustment(*workspace, first, 0, added.done());
    settle();
    EXPECT_TRUE(added.succeeded());
    ASSERT_EQ(adjustments().size(), 2u);
    EXPECT_EQ(adjustments()[0].settings.exposure, -1.0f);

    const auto second = drag();
    Outcome removed, late;
    core::removeLocalAdjustment(*workspace, A, {}, 1, Actor::User, removed.done());
    settle();
    core::commitLocalAdjustment(*workspace, second, 0, late.done());
    settle();
    EXPECT_FALSE(late.succeeded());
    ASSERT_EQ(adjustments().size(), 1u);
    EXPECT_EQ(adjustments()[0].settings.exposure, -1.0f);
}
