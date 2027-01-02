#include <random>
#include <cmath>
#include <limits>
#include <numbers>
#include <model/geometry.h>
#include "checks.h"
#include "fake_gpu.h"
#include "fringe_measurement.h"
#include <noise_bands.h>
#include <mosaic_noise.h>
#include <noise_model.h>
#include <photo_noise.h>
#include "probe_area.h"
#include "strips.h"

namespace
{
const float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
const model::PhotoId A{"A"};
const model::PhotoInfo PHOTO = testInfo(6000, 4000);

ErrorCode problemOf(const model::RenderRequest & request)
{
    const auto result = render::checkRequest(request);
    return result ? throw std::runtime_error("accepted") : result.error().code;
}
}

TEST(CheckRequest, AcceptsUsualRequests)
{
    auto good = request(A);
    EXPECT_TRUE(render::checkRequest(good));
    good.region = {0.9f, 0.7f, 0.1f, 0.3f};
    good.output_size = {8000, 1};
    EXPECT_TRUE(render::checkRequest(good));
}

TEST(CheckRequest, RejectsBadRegions)
{
    const float infinite = std::numeric_limits<float>::infinity();
    for (const model::Rect region : {model::Rect{0, 0, 0, 1}, {0, 0, 1, 0}, {0, 0, -1, 1}, {-0.1f, 0, 0.5f, 1}, {0.6f, 0, 0.5f, 1},
             {0, 0.6f, 1, 0.5f}, {0, 0, 1.1f, 1}, {NOT_A_NUMBER, 0, 1, 1}, {0, NOT_A_NUMBER, 1, 1}, {0, 0, NOT_A_NUMBER, 1},
             {0, 0, 1, NOT_A_NUMBER}, {0, 0, infinite, 1}, {-infinite, 0, 1, 1}, {1, 0, 1, 1}})
    {
        auto bad = request(A);
        bad.region = region;
        EXPECT_EQ(problemOf(bad), ErrorCode::InvalidValue) << region.x << " " << region.y << " " << region.width << " " << region.height;
    }
}

TEST(CheckRequest, RejectsBadSizesAndFormats)
{
    const int32_t most = std::numeric_limits<int32_t>::max();
    for (const model::Size size : {model::Size{0, 10}, {10, 0}, {-1, 10}, {10, -1}, {most, most}, {65536, 1}, {65535, 65535},
             {std::numeric_limits<int32_t>::min(), 1}})
        EXPECT_EQ(problemOf(request(A, size)), ErrorCode::InvalidValue) << size.width << " x " << size.height;
    auto bad = request(A);
    bad.format = OutputFormat(17);
    EXPECT_EQ(problemOf(bad), ErrorCode::InvalidValue);
}

TEST(CheckRequest, RejectsIncompleteSettings)
{
    const auto check = [](auto change) {
        auto bad = request(A);
        auto state = *bad.state;
        auto profile = *bad.profile;
        change(bad, state, profile);
        if (bad.state)
            bad.state = std::make_shared<const model::EditState>(state);
        if (bad.profile)
            bad.profile = std::make_shared<const color::CameraProfile>(profile);
        return problemOf(bad);
    };
    EXPECT_EQ(check([](auto & r, auto &, auto &) { r.state = nullptr; }), ErrorCode::InvalidValue);
    EXPECT_EQ(check([](auto & r, auto &, auto &) { r.profile = nullptr; }), ErrorCode::InvalidValue);
    EXPECT_EQ(check([](auto & r, auto &, auto &) { r.white_balance = {0.0f, 0.0f}; }), ErrorCode::InvalidValue);
    EXPECT_EQ(check([](auto & r, auto &, auto &) { r.white_balance = {5000.0f, NOT_A_NUMBER}; }), ErrorCode::InvalidValue);
    EXPECT_EQ(check([](auto &, auto & s, auto &) { s.tone.exposure = NOT_A_NUMBER; }), ErrorCode::InvalidValue);
    EXPECT_EQ(check([](auto &, auto & s, auto &) { s.colour.vibrance = NOT_A_NUMBER; }), ErrorCode::InvalidValue);
    EXPECT_EQ(check([](auto &, auto & s, auto &) { s.tone.curve.points = {{0.0f, 0.0f}, {NOT_A_NUMBER, 1.0f}}; }), ErrorCode::InvalidValue);
    EXPECT_EQ(check([](auto &, auto & s, auto &) { s.tone.curve.points = {{0.5f, 0.0f}, {0.0f, 0.2f}, {0.5f, 1.0f}}; }), ErrorCode::InvalidValue);
    EXPECT_EQ(check([](auto &, auto & s, auto &) { s.framing.crop.width = 0.0f; }), ErrorCode::InvalidValue);
    EXPECT_EQ(check([](auto &, auto & s, auto &) { s.framing.turn = 45; }), ErrorCode::InvalidValue);
    EXPECT_EQ(check([](auto &, auto & s, auto &) { s.process_version = 1; }), ErrorCode::Unsupported);
    EXPECT_EQ(check([](auto &, auto &, auto & p) { p.T_ColorMatrices.pop_back(); }), ErrorCode::InvalidValue);
    EXPECT_EQ(check([](auto &, auto &, auto & p) { p.T_ForwardMatrices.resize(1); }), ErrorCode::InvalidValue);
    EXPECT_EQ(check([](auto &, auto &, auto & p) { p.calibration_temperatures.clear(); }), ErrorCode::InvalidValue);
    EXPECT_EQ(check([](auto &, auto &, auto & p) {
        p.look_table = std::make_shared<color::HueSatMap>(testTable(6, 5, 2));
        p.look_table->deltas.pop_back();
    }), ErrorCode::InvalidValue);
}

TEST(CheckSensor, RejectsWhatTheKernelsCannotRead)
{
    const auto check = [](auto change) {
        model::SensorInfo sensor = testInfo(100, 80).sensor;
        change(sensor);
        const auto result = render::checkSensor(sensor);
        return result ? std::optional<ErrorCode>() : result.error().code;
    };
    EXPECT_EQ(check([](auto &) {}), std::nullopt);
    EXPECT_EQ(check([](auto & s) { s.size.width = 0; }), ErrorCode::Corrupt);
    EXPECT_EQ(check([](auto & s) { s.linearization.active_area = {1, 0, 100, 80}; }), ErrorCode::Corrupt);
    EXPECT_EQ(check([](auto & s) { s.linearization.active_area = {std::numeric_limits<int32_t>::max(), 0, 1, 1}; }), ErrorCode::Corrupt);
    EXPECT_EQ(check([](auto & s) { s.linearization.active_area.h = 0; }), ErrorCode::Corrupt);
    EXPECT_EQ(check([](auto & s) { s.linearization.white_level = 512.0f; }), ErrorCode::Corrupt);
    EXPECT_EQ(check([](auto & s) { s.mosaic.pattern = color::MosaicInfo::PATTERN_NON_SET; }), ErrorCode::Unsupported);
    EXPECT_EQ(check([](auto & s) { s.mosaic.pattern = color::MosaicInfo::PATTERN_XTRANS; }), std::nullopt);
    EXPECT_EQ(check([](auto & s) { s.mosaic = {.pattern = color::MosaicInfo::PATTERN_XTRANS, .xtrans{3}}; }), ErrorCode::Unsupported);
}

TEST(StripPlanner, CoversTheImageWithoutGaps)
{
    render::StripPlanner planner;
    for (const model::Size size : {model::Size{1, 1}, {1, 65535}, {60, 40}, {6000, 4000}, {65535, 100}, {4000, 6001}})
    {
        int32_t row = 0;
        while (row < size.height)
        {
            const render::Strip strip = planner.next(size, row, false);
            ASSERT_EQ(strip.first_row, row);
            ASSERT_GT(strip.rows, 0);
            row += strip.rows;
        }
        EXPECT_EQ(row, size.height);
    }
}

TEST(StripPlanner, AimsAtTheSameTimeOnEveryDevice)
{
    const model::Size size{6000, 4000};
    for (const double pixels_per_ms : {30e3, 150e3, 10e6})
    {
        render::StripPlanner planner;
        render::Strip strip;
        for (int i = 0; i < 10; ++i)
        {
            strip = planner.next(size, 0, false);
            planner.measured(size, strip, std::chrono::duration<double, std::milli>(6000.0 * strip.rows / pixels_per_ms));
        }
        const double pixels = 6000.0 * strip.rows;
        EXPECT_LE(pixels / pixels_per_ms, 8.0);
        EXPECT_LE(pixels, 2097152.0);
        EXPECT_GE(pixels, std::min(3.0 * pixels_per_ms, 1900e3));
    }
}

TEST(StripPlanner, VisiblePreviewsAreLimitedOnlyByMemory)
{
    render::StripPlanner planner;
    planner.measured({6000, 4000}, planner.next({6000, 4000}, 0, false), 1000ms);
    EXPECT_EQ(planner.next({1500, 1000}, 0, true).rows, 1000);
    EXPECT_LT(planner.next({1500, 1000}, 0, false).rows, 1000);
    EXPECT_LE(6000 * planner.next({6000, 4000}, 0, true).rows, 1 << 21);
}

TEST(RenderSetup, PlacesTheRegion)
{
    auto part = request(A, {1500, 500});
    part.region = {0.25f, 0.5f, 0.5f, 0.25f};
    const render::RenderSetup setup = render::prepareRender(part, PHOTO);
    EXPECT_EQ(setup.output_to_sensor, (render::Matrix{2, 0, 1500, 0, 2, 2000, 0, 0, 1}));
    EXPECT_EQ(setup.output_size, part.output_size);
}

TEST(RenderSetup, PlacesTheRegionOnTheUprightImage)
{
    model::PhotoInfo portrait = PHOTO;
    portrait.orientation = color::Orientation::Rotate90;
    auto part = request(A, {1000, 750});
    part.region = {0.25f, 0.5f, 0.5f, 0.25f};
    EXPECT_EQ(render::prepareRender(part, portrait).output_to_sensor,
              (render::Matrix{0, 2, 3000, -2, 0, 3000, 0, 0, 1}));
}

TEST(RenderSetup, FullSizeTakesEveryPixelOnceInAllOrientations)
{
    const int32_t right = 6000, bottom = 4000;
    const std::array<render::Matrix, 8> expected = {{
        {1, 0, 0, 0, 1, 0, 0, 0, 1},
        {-1, 0, float(right), 0, 1, 0, 0, 0, 1},
        {-1, 0, float(right), 0, -1, float(bottom), 0, 0, 1},
        {1, 0, 0, 0, -1, float(bottom), 0, 0, 1},
        {0, 1, 0, 1, 0, 0, 0, 0, 1},
        {0, 1, 0, -1, 0, float(bottom), 0, 0, 1},
        {0, -1, float(right), -1, 0, float(bottom), 0, 0, 1},
        {0, -1, float(right), 1, 0, 0, 0, 0, 1},
    }};
    for (int exif = 1; exif <= 8; ++exif)
    {
        model::PhotoInfo photo = PHOTO;
        photo.orientation = color::Orientation(exif);
        const model::Size size = exif < 5 ? model::Size{6000, 4000} : model::Size{4000, 6000};
        EXPECT_EQ(render::prepareRender(request(A, size), photo).output_to_sensor, expected[exif - 1]) << exif;
    }
}

TEST(RenderSetup, HalvesThePhotoOnlyForSmallImages)
{
    for (const auto & [width, halvings] : {std::pair{9000, 0}, {6000, 0}, {2001, 0}, {2000, 1}, {1500, 1}, {1000, 2}, {320, 3}, {1, 11}})
        EXPECT_EQ(render::prepareRender(request(A, {width, std::max(width * 2 / 3, 1)}), PHOTO).halvings, halvings) << width;
}

TEST(RenderSetup, BlownOutSensorIsNeutralInEveryWhiteBalance)
{
    const auto profile = testProfile();
    Eigen::Matrix3f forward;
    forward << 0.60f, 0.25f, 0.1142f, 0.25f, 0.80f, -0.05f, 0.02f, -0.15f, 0.9551f;
    profile->T_ForwardMatrices = {forward, forward};
    for (const float temperature : {1700.0f, 2850.0f, 5000.0f, 9000.0f, 50000.0f})
    {
        for (const float tint : {-100.0f, 0.0f, 100.0f})
        {
            auto custom = request(A);
            custom.profile = profile;
            custom.white_balance = {temperature, tint};
            const render::RenderSetup setup = render::prepareRender(custom, PHOTO);
            EXPECT_NEAR(std::ranges::max(setup.camera_white), 1.0f, 1e-6f);
            EXPECT_GT(std::ranges::min(setup.camera_white), 0.0f);
            for (int row = 0; row < 3; ++row)
            {
                float channel = 0.0f;
                for (int column = 0; column < 3; ++column)
                    channel += setup.camera_to_pro_photo[row * 3 + column] * setup.camera_white[column];
                EXPECT_NEAR(channel, 1.0f, 1e-3f) << temperature << " K, tint " << tint;
            }
        }
    }
}

TEST(RenderSetup, NegativeExposureUsesTheRoomAboveWhite)
{
    render::RenderSetup setup;
    setup.camera_to_pro_photo = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    setup.camera_white = {0.5f, 1.0f, 0.8f};
    setup.blown = std::exp2(-0.5f);
    const std::array<float, 3> scales{0.7f, 0.35f, 0.4375f};
    const render::WhiteSetup clipped = render::whiteSetup(setup, scales);
    EXPECT_FLOAT_EQ(clipped.camera_white[1], 0.35f);
    EXPECT_EQ(clipped.exposure, setup.blown);
    EXPECT_EQ(render::photoHeadroom(setup, scales), 1.0f);

    setup.keeps_hue = true;
    EXPECT_NEAR(render::photoHeadroom(setup, scales), 1.0f / 0.35f, 1e-5f);
    const render::WhiteSetup half = render::whiteSetup(setup, scales);
    EXPECT_NEAR(half.camera_white[1], 0.35f * std::sqrt(2.0f), 1e-6f);
    EXPECT_NEAR(half.camera_to_pro_photo[4] * half.camera_white[1], 1.0f, 1e-6f);
    EXPECT_NEAR(half.exposure, 1.0f, 1e-6f);

    setup.blown = 0.125f;
    const render::WhiteSetup all = render::whiteSetup(setup, scales);
    EXPECT_NEAR(all.camera_white[1], 1.0f, 1e-6f);
    EXPECT_NEAR(all.exposure, 0.125f / 0.35f, 1e-5f);
}

TEST(RenderSetup, TheWhiteBalanceDoesNotChangeTheBrightnessOfAPhotoThatAsksToBeDarker)
{
    model::PhotoInfo photo = PHOTO;
    photo.as_shot_neutral = {0.5f, 1.0f, 0.7f};
    auto wanted = request(A);
    auto profile = std::make_shared<color::CameraProfile>(*wanted.profile);
    profile->total_baseline_exposure = -3.0f;
    wanted.profile = profile;
    for (const float temperature : {3000.0f, 9000.0f})
    {
        wanted.white_balance.setTempTint(temperature, 0.0f);
        EXPECT_FLOAT_EQ(render::prepareRender(wanted, photo).blown, 0.5f);
    }
}

TEST(RenderSetup, PlacesGradientsInEveryOrientation)
{
    for (int orientation = 1; orientation <= 8; ++orientation)
    {
        model::PhotoInfo photo = PHOTO;
        photo.orientation = color::Orientation(orientation);
        auto edited = request(A, {300, 200});
        auto state = std::make_shared<model::EditState>(*edited.state);
        state->framing = {{0.1f, 0.2f, 0.7f, 0.6f}, 8.0f, 90};
        const model::LinearShape line{{0.2f, 0.3f}, {0.7f, 0.6f}};
        const model::RadialShape ellipse{{0.4f, 0.5f}, 0.3f, 0.1f, 20.0f, 0.5f};
        state->local_adjustments = {{line, {.exposure = 1.0f}}, {line, {}}, {ellipse, {.exposure = 1.0f}}};
        edited.state = state;
        edited.region = {0.1f, 0.2f, 0.6f, 0.5f};
        const render::RenderSetup setup = render::prepareRender(edited, photo);
        ASSERT_EQ(setup.local.value().gradients.size(), 2u);
        const color::Rect2i & area = photo.sensor.linearization.active_area;
        const color::Geometry geometry = model::geometryOf(photo, *state);
        for (const Eigen::Vector2f pixel : {Eigen::Vector2f(0.0f, 0.0f), Eigen::Vector2f(300.0f, 50.0f), Eigen::Vector2f(120.0f, 200.0f)})
        {
            const Eigen::Vector2f sensor = geometry.imageToSensor({0.1f + 0.6f * pixel.x() / 300.0f, 0.2f + 0.5f * pixel.y() / 200.0f})
                .cwiseProduct(Eigen::Vector2f(float(area.w), float(area.h)));
            const auto at = [&](const std::array<float, 6> & m, size_t row) {
                return m[row * 3] * pixel.x() + m[row * 3 + 1] * pixel.y() + m[row * 3 + 2];
            };
            const Eigen::Vector2f start(0.2f * area.w, 0.3f * area.h), way = Eigen::Vector2f(0.7f * area.w, 0.6f * area.h) - start;
            EXPECT_NEAR(at(setup.local->gradients[0].place, 0), (sensor - start).dot(way) / way.squaredNorm(), 2e-3f) << orientation;
            const Eigen::Vector2f offset = sensor - Eigen::Vector2f(0.4f * area.w, 0.5f * area.h);
            const float angle = 20.0f * std::numbers::pi_v<float> / 180.0f;
            const Eigen::Vector2f unit((std::cos(angle) * offset.x() + std::sin(angle) * offset.y()) / (0.3f * area.w),
                (-std::sin(angle) * offset.x() + std::cos(angle) * offset.y()) / (0.1f * area.w));
            EXPECT_NEAR(at(setup.local->gradients[1].place, 0) * ellipse.feather, unit.x(), 1e-2f) << orientation;
            EXPECT_NEAR(at(setup.local->gradients[1].place, 1) * ellipse.feather, unit.y(), 1e-2f) << orientation;
        }
    }
}

TEST(RenderSetup, HasLightOnlyWhenASettingIsUsed)
{
    auto edited = request(A);
    EXPECT_FALSE(render::prepareRender(edited, PHOTO).light);
    const std::vector<std::function<void(model::EditState &)>> edits = {
        [](auto & state) { state.tone.contrast = 1.0f; }, [](auto & state) { state.tone.highlights = 1.0f; },
        [](auto & state) { state.tone.shadows = 1.0f; }, [](auto & state) { state.tone.whites = 1.0f; },
        [](auto & state) { state.colour.vibrance = 1.0f; }, [](auto & state) { state.colour.saturation = 1.0f; }};
    for (const auto & edit : edits)
    {
        auto state = std::make_shared<model::EditState>(*edited.state);
        edit(*state);
        auto changed = edited;
        changed.state = state;
        EXPECT_TRUE(render::prepareRender(changed, PHOTO).light);
    }
}

TEST(RenderSetup, HighlightsOpenTheRoomAboveWhiteAndNothingElseGetsDarker)
{
    render::RenderSetup setup;
    setup.camera_to_pro_photo = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    setup.camera_white = {0.5f, 1.0f, 0.8f};
    setup.black = 0.01f;
    setup.keeps_hue = true;
    const std::array<float, 3> scales{0.7f, 0.35f, 0.4375f};
    const auto brightness = [](const render::WhiteSetup & white, float stored) {
        return stored * white.camera_to_pro_photo[4] * white.exposure;
    };
    for (const float blown : {2.0f, 0.7f})
    {
        setup.blown = blown;
        setup.light.reset();
        const render::WhiteSetup usual = render::whiteSetup(setup, scales);
        EXPECT_EQ(usual.headroom, 1.0f);
        float limit = usual.limit;
        for (const float highlights : {-0.01f, -0.5f, -1.0f})
        {
            setup.light = render::LightSetup{.highlights = highlights};
            const render::WhiteSetup open = render::whiteSetup(setup, scales);
            EXPECT_GT(open.limit, limit);
            EXPECT_GT(open.headroom, 1.0f);
            for (const float stored : {0.02f, 0.1f, 0.15f})
                EXPECT_NEAR(brightness(open, stored), brightness(usual, stored), 1e-5f);
            limit = open.limit;
        }
        EXPECT_NEAR(limit, 1.0f / 0.35f, 1e-5f);
    }
}

TEST(RenderSetup, PutsTheUsersCurveAfterTheLook)
{
    auto plain = request(A);
    const render::RenderSetup standard = render::prepareRender(plain, PHOTO);
    ASSERT_EQ(standard.tone_curve.size(), color::getDefaultToneTableSize() / sizeof(float));
    EXPECT_EQ(standard.tone_curve[100], color::getDefaultToneTableData()[100]);
    EXPECT_TRUE(standard.look_curve.empty());
    EXPECT_TRUE(standard.user_curve.empty());

    auto profile = testProfile();
    auto look = std::make_shared<color::CameraLook>();
    look->curve = {0.0f, 0.4f, 1.0f};
    profile->look = look;
    plain.profile = profile;
    const render::RenderSetup with_look = render::prepareRender(plain, PHOTO);
    EXPECT_EQ(with_look.look_curve, look->curve);
    EXPECT_EQ(with_look.look_stage.size(), look->stage.size());
    EXPECT_FLOAT_EQ(with_look.user_curve[256], 256.0f / float(with_look.user_curve.size() - 1));

    auto state = std::make_shared<model::EditState>();
    state->tone.curve.points = {{0.0f, 0.0f}, {0.5f, 0.75f}, {1.0f, 1.0f}};
    plain.state = state;
    EXPECT_NEAR(render::prepareRender(plain, PHOTO).user_curve[512], 0.75f, 1e-3f);
}

TEST(RenderSetup, NaturalIsStraightAndHasNoDefaultBlack)
{
    auto natural = request(A);
    auto profile = testProfile();
    profile->is_natural = true;
    natural.profile = profile;
    const render::RenderSetup setup = render::prepareRender(natural, PHOTO);
    EXPECT_EQ(setup.black, 0.0f);
    ASSERT_GT(setup.tone_curve.size(), 1u);
    for (size_t i = 0; i < setup.tone_curve.size(); ++i)
        ASSERT_FLOAT_EQ(setup.tone_curve[i], float(i) / float(setup.tone_curve.size() - 1));
    EXPECT_TRUE(setup.user_curve.empty());
}

TEST(RenderSetup, TakesOverTheTables)
{
    auto profile = testProfile();
    profile->hue_sat_map = {testTable(6, 5, 1), testTable(6, 5, 1)};
    auto with_tables = request(A);
    with_tables.profile = profile;
    const render::RenderSetup setup = render::prepareRender(with_tables, PHOTO);
    ASSERT_TRUE(setup.hue_sat_map);
    EXPECT_FALSE(setup.look_table);
    EXPECT_EQ(setup.hue_sat_map->hues, 6);
    EXPECT_EQ(setup.hue_sat_map->saturations, 5);
    ASSERT_EQ(setup.hue_sat_map->deltas.size(), 6u * 5u * 4u);
    EXPECT_FLOAT_EQ(setup.hue_sat_map->deltas[4], -5.0f);
    EXPECT_FLOAT_EQ(setup.hue_sat_map->deltas[5], 0.85f);
}

TEST(DemosaicMultipliers, ComeFromTheAsShotWhite)
{
    model::PhotoInfo photo = PHOTO;
    photo.as_shot_neutral = Eigen::Vector3f(0.5f, 1.0f, 0.8f);
    EXPECT_EQ(render::demosaicMultipliers(photo), (std::array{1.0f, 0.5f, 0.625f}));
    photo.as_shot_neutral = Eigen::Vector3f(0.01f, 1.0f, 0.5f);
    EXPECT_EQ(render::demosaicMultipliers(photo), (std::array{1.0f, 0.125f, 0.125f}));
}

TEST(DemosaicMultipliers, FallBackToDaylight)
{
    model::PhotoInfo photo = PHOTO;
    photo.as_shot_neutral.reset();
    const std::array<float, 3> daylight = render::demosaicMultipliers(photo);
    EXPECT_FLOAT_EQ(std::ranges::max(daylight), 1.0f);
    EXPECT_LT(daylight[1], 0.9f);
    for (const Eigen::Vector3f unusable : {Eigen::Vector3f(0.0f, 1.0f, 0.5f), Eigen::Vector3f(NOT_A_NUMBER, 1.0f, 0.5f)})
    {
        photo.as_shot_neutral = unusable;
        EXPECT_EQ(render::demosaicMultipliers(photo), daylight);
    }
}

TEST(FringeMeasurement, FindsHowFarTheColoursAreMoved)
{
    const int32_t width = 1800, height = 1200;
    const double unit = height / 2.0;
    const auto scene = [](double x, double y) {
        return 0.3 + 0.1 * std::sin(x * 0.31 + 2.0 * std::sin(y * 0.023)) + 0.1 * std::sin(y * 0.27 + 3.0 * std::sin(x * 0.017));
    };
    const auto shifted = [&](double x, double y, double linear, double cubic, double offset) {
        const double from_x = x - width / 2.0, from_y = y - height / 2.0;
        const double distance = std::hypot(from_x, from_y) / unit;
        const double change = (linear + cubic * distance * distance) / unit;
        return scene(x + from_x * change + offset, y + from_y * change);
    };
    std::vector<uint16_t> samples;
    for (int32_t y = 0; y < height; ++y)
        for (int32_t x = 0; x < width; ++x)
        {
            const double value = (x + y) % 2 == 1 ? scene(x + 0.5, y + 0.5) :
                y % 2 == 0 ? 0.6 * shifted(x + 0.5, y + 0.5, -1.0, -0.2, 0.3) : 0.8 * shifted(x + 0.5, y + 0.5, 0.6, 0.1, 0.0);
            samples.push_back(uint16_t(512.0 + value * (16000.0 - 512.0)));
        }
    const model::PhotoInfo info = testInfo(width, height);
    const auto fringes = render::measureFringes(info.sensor, std::as_bytes(std::span(samples)));
    ASSERT_TRUE(fringes);
    EXPECT_NEAR((fringes->red.at(1.0) - 1.0) * unit, 1.2 * render::SHARE_AFTER_DEMOSAICING, 0.05);
    EXPECT_NEAR((fringes->blue.at(1.0) - 1.0) * unit, -0.7 * render::SHARE_AFTER_DEMOSAICING, 0.05);
    EXPECT_NEAR(fringes->red_offset.x(), -0.3 * render::SHARE_AFTER_DEMOSAICING, 0.05);
    EXPECT_NEAR(fringes->blue_offset.x(), 0.0, 0.05);

    std::ranges::fill(samples, uint16_t(3000));
    EXPECT_FALSE(render::measureFringes(info.sensor, std::as_bytes(std::span(samples))));
}

class AverageColour : public testing::Test
{
protected:
    /// The fake photo has its own coordinates as red and green.
    Eigen::Vector3f average(model::Point point, float radius)
    {
        return render::averageColour(gpu, photo, photo.size, point, radius);
    }

    FakeGpuState state;
    FakeGpu gpu{state};
    FakeGpu::Photo photo{state, 'A', {100, 80}};
};

TEST_F(AverageColour, IsCentredOnThePoint)
{
    EXPECT_EQ(average({0.5f, 0.5f}, 0.05f), Eigen::Vector3f(50, 40, 1));
}

TEST_F(AverageColour, UsesOnlyPixelsInsideThePhoto)
{
    EXPECT_EQ(average({1.0f, 1.0f}, 0.0f), Eigen::Vector3f(99, 79, 1));
    const Eigen::Vector3f corner = average({0.0f, 0.0f}, 0.025f);
    EXPECT_NEAR(corner.x(), (0 + 1 + 2 + 0 + 1 + 2 + 0 + 1) / 8.0f, 1e-5f);
    EXPECT_NEAR(corner.y(), (0 + 0 + 0 + 1 + 1 + 1 + 2 + 2) / 8.0f, 1e-5f);
    const Eigen::Vector3f opposite = average({1.0f, 1.0f}, 0.025f);
    EXPECT_NEAR(opposite.x(), 99.0f - corner.x(), 1e-4f);
    EXPECT_NEAR(opposite.y(), 79.0f - corner.y(), 1e-4f);
    EXPECT_NEAR(average({0.5f, 0.5f}, 1.0f).x(), 49.5f, 1e-3f);
}

TEST_F(AverageColour, ReadsLargeAreasInParts)
{
    FakeGpu::Photo large{state, 'L', {3000, 2000}};
    const Eigen::Vector3f colour = render::averageColour(gpu, large, large.size, {0.5f, 0.5f}, 1.0f);
    EXPECT_NEAR(colour.x(), 1499.5f, 0.01f);
    EXPECT_NEAR(colour.y(), 999.5f, 0.01f);
    EXPECT_GT(state.steps().size(), 5u);
}

TEST(NoiseModel, LargerPixelsHaveLessNoise)
{
    model::PhotoInfo photo;
    photo.metadata.iso = 1600;
    photo.sensor.linearization.active_area = color::Rect2i(0, 0, 6000, 4000);
    const auto scaleWith = [&](std::optional<float> pitch) {
        photo.sensor.pixel_pitch = pitch;
        return render::sensorNoise(photo).scale;
    };
    const float measured = scaleWith({});
    EXPECT_EQ(scaleWith(3.72f), measured);
    EXPECT_NEAR(scaleWith(2.63f) / measured, 2.0f, 0.01f);
    EXPECT_FLOAT_EQ(scaleWith(5.95f), 0.5f * measured);
    EXPECT_FLOAT_EQ(scaleWith(1.2f), 4.0f * measured);
    photo.sensor.linearization.active_area = color::Rect2i(0, 0, 4672, 3104);
    EXPECT_FLOAT_EQ(scaleWith(5.0f), measured);
}

TEST(NoiseModel, IsTheSameInTheFileWhenItsWhiteIsLower)
{
    model::PhotoInfo photo;
    photo.metadata.iso = 2500;
    photo.sensor.linearization.black_level = 2048.0f;
    const auto noiseWith = [&](std::string model, float white) {
        photo.metadata.model = model;
        photo.sensor.linearization.white_level = white;
        return render::sensorNoise(photo);
    };
    const model::SensorNoise full = noiseWith("Canon EOS 77D", 14338.0f), low = noiseWith("Canon EOS 77D", 10755.0f);
    EXPECT_NEAR(low.scale / full.scale, 12290.0f / 8707.0f, 1e-4f);
    EXPECT_NEAR(low.offset / full.offset, 12290.0f / 8707.0f * 12290.0f / 8707.0f, 1e-4f);
    EXPECT_EQ(noiseWith("Canon EOS 77D", 65535.0f).scale, full.scale);
    EXPECT_EQ(noiseWith("Another camera", 10755.0f).scale, full.scale);
}

TEST(MosaicNoise, IsMeasuredBesideTexture)
{
    const int32_t width = 1600, height = 1600;
    const model::SensorNoise noise{8e-4f, 1e-6f}, estimate{1.6e-3f, 8e-6f};
    constexpr float BLACK = 2000.0f, RANGE = 60000.0f;
    std::mt19937 random(7);
    std::normal_distribution<float> normal;
    std::vector<uint16_t> values;
    for (int32_t y = 0; y < height; ++y)
        for (int32_t x = 0; x < width; ++x)
        {
            const float texture = x / 200 % 2 == 0 ? 1.0f : 1.0f + 0.4f * std::sin(float(x * y) * 0.7f);
            const float value = (0.005f + 0.4f * float(y / 100) / 16.0f) * texture;
            const float noisy = value + normal(random) * std::sqrt(noise.scale * value + noise.offset);
            values.push_back(uint16_t(std::clamp(BLACK + RANGE * (x < 1520 ? noisy : 0.0f), 0.0f, 65535.0f)));
        }
    color::MosaicInfo mosaic;
    mosaic.pattern = color::MosaicInfo::Pattern(1);
    mosaic.data_format = color::SampleType::UInt16;
    color::LinearizationInfo levels;
    levels.black_level = BLACK;
    levels.white_level = BLACK + RANGE;
    levels.active_area = color::Rect2i(0, 0, width, height);
    const color::SampleReader samples(mosaic, levels, std::as_bytes(std::span(values)), width);
    const model::SensorNoise measured = render::measuredNoise(samples, mosaic, levels.active_area, 1600.0f, estimate);
    EXPECT_NEAR(measured.scale / noise.scale, 1.0f, 0.1f);
    EXPECT_NEAR(measured.offset / noise.offset, 1.0f, 0.5f);
    EXPECT_EQ(render::measuredNoise(samples, mosaic, levels.active_area, 200.0f, estimate).scale, estimate.scale);
    EXPECT_FLOAT_EQ(render::measuredNoise(samples, mosaic, levels.active_area, 1600.0f, {1e-4f, 1e-6f}).scale, 2e-4f);
}

TEST(PhotoNoise, OfNeighboursThatDependOnEachOtherIsMeasuredBesideTexture)
{
    const int32_t side = 1024;
    std::mt19937 random(5);
    std::normal_distribution<float> normal;
    std::vector<render::Plane> noise;
    for (int channel = 0; channel < 3; ++channel)
        noise.push_back(render::smoothed(render::Plane::NullaryExpr(side, side, [&] { return normal(random); }), 1));
    const auto levelOf = [](int32_t y) { return 0.05f + 0.1f * float(y / 128); };
    std::vector<uint16_t> values;
    for (int32_t y = 0; y < side; ++y)
        for (int32_t x = 0; x < side; ++x)
            for (const render::Plane & plane : noise)
            {
                const float level = levelOf(y), texture = x < side / 2 ? 0.0f : 0.02f * std::sin(float(x)) * std::cos(1.3f * float(y));
                values.push_back(uint16_t(std::clamp(level + std::sqrt(1e-3f * level) * plane(y, x) + texture, 0.0f, 1.0f) * 65535.0f + 0.5f));
            }
    const render::ColourSamples samples{values, side, {0, 0, side, side}};
    const cvl::DetailNoise measured = render::measureNoise(samples, {1.0f, 1.0f, 1.0f}, {});

    render::Plane rest = 0.25f * (noise[0] + 2.0f * noise[1] + noise[2]);
    for (size_t band = 0; band < 4; ++band)
    {
        const render::Plane smooth = render::smoothed(rest, 1 << band);
        const float expected = 1e-3f * render::varianceOf(rest - smooth);
        rest = smooth;
        const auto & [red, green, blue, constant] = measured.bands[0][band];
        for (const float level : {0.05f, 0.35f, 0.75f})
            EXPECT_NEAR(((red + green + blue) * level + constant) / (expected * level), 1.0f, 0.25f) << band << " " << level;
    }
    const cvl::DetailNoise limited = render::measureNoise(samples, {1.0f, 1.0f, 1.0f}, model::SensorNoise{1e-5f, 0.0f});
    EXPECT_LT(limited.bands[0][0][0] + limited.bands[0][0][1] + limited.bands[0][0][2], 2e-5f);
}
