#include <functional>
#include <set>
#include <type_traits>
#include <gtest/gtest.h>
#include <model/analysis.h>
#include <model/edit.h>
#include <model/photo.h>
#include <model/render.h>
#include <model/tone.h>

namespace
{
class FakeSource : public model::PhotoSource
{
public:
    model::Result<model::PhotoInfo> readInfo(const model::PhotoId & photo) override
    {
        if (photo.path.extension() != ".CR2")
            return std::unexpected(model::Error{model::ErrorCode::Unsupported, "not a raw file"});
        model::PhotoInfo info;
        info.own_profiles.resize(1);
        info.own_profile_is_approximate = true;
        info.metadata.make = "Canon";
        info.metadata.model = "Canon EOS 77D";
        info.metadata.picture_style = "Neutral";
        info.sensor.size = {4, 2};
        info.sensor.mosaic.data_format = color::SampleType::UInt16;
        return info;
    }
    model::Result<std::vector<std::byte>> readSensorData(const model::PhotoId &) override
    {
        return std::vector<std::byte>(4 * 2 * 2);
    }
    model::Result<model::Image> readPreview(const model::PhotoId &, int32_t) override
    {
        return std::unexpected(model::Error{model::ErrorCode::NotFound, "no preview"});
    }
};

class FakeRenderer : public model::Renderer
{
public:
    void render(model::RenderRequest request, RenderDone done) override
    {
        if (!request.profile || request.white_balance.temperature() <= 0.0f)
            return done(std::unexpected(model::Error{model::ErrorCode::InvalidValue, "incomplete request"}));
        model::RenderResult result;
        result.image.size = request.output_size;
        result.image.format = request.format;
        done(std::move(result));
    }
    void probe(const model::PhotoId &, model::Point, float, ProbeDone done) override
    {
        done(std::unexpected(model::Error{model::ErrorCode::GpuFailure, "lost"}));
    }
};

class FakeAnalysis : public model::Analysis
{
public:
    model::Result<model::PhotoFacts> analyse(const model::PhotoId &) override
    {
        return model::PhotoFacts{Eigen::Vector3f(0.5f, 1.0f, 0.7f)};
    }
};
}

TEST(EditState, EveryFieldTakesPartInTheComparison)
{
    const model::EditState original;
    EXPECT_EQ(original, model::EditState());
    const std::function<void(model::EditState &)> changes[] = {
        [](auto & s) { s.process_version = 1; },
        [](auto & s) { s.profile.name = "Neutral"; },
        [](auto & s) { s.profile.version = 2; },
        [](auto & s) { s.white_balance.custom.emplace(5000.0f, 0.0f); },
        [](auto & s) { s.tone.exposure = 0.5f; },
        [](auto & s) { s.tone.contrast = 6.0f; },
        [](auto & s) { s.tone.highlights = 6.0f; },
        [](auto & s) { s.tone.shadows = 6.0f; },
        [](auto & s) { s.tone.whites = 6.0f; },
        [](auto & s) { s.tone.blacks = 6.0f; },
        [](auto & s) { s.colour.vibrance = 6.0f; },
        [](auto & s) { s.colour.saturation = 6.0f; },
        [](auto & s) { s.tone.curve.points = {{0.0f, 0.0f}, {1.0f, 0.9f}}; },
        [](auto & s) { s.framing.crop.width = 0.5f; },
        [](auto & s) { s.framing.angle = 1.0f; },
        [](auto & s) { s.framing.turn = 90; },
    };
    for (const auto & change : changes)
    {
        model::EditState changed;
        change(changed);
        EXPECT_NE(changed, original);
    }
}

TEST(EditState, StartsWithTodaysDefaults)
{
    const model::EditState state;
    const color::ColorParameters today;
    EXPECT_FALSE(state.white_balance.custom);
    EXPECT_EQ(state.tone.exposure, today.exposure);
    EXPECT_EQ(model::blackPointOf(state.tone.blacks), today.shadows);
    EXPECT_EQ(state.tone.curve.points, today.tone_control_points);
}

TEST(Blacks, ReachTheOldRangeAndComeBack)
{
    EXPECT_FLOAT_EQ(model::blackPointOf(100.0f), -100.0f);
    EXPECT_FLOAT_EQ(model::blackPointOf(-100.0f), 100.0f);
    EXPECT_EQ(model::blacksFromOldShadows(5.0f), 0.0f);
    for (const float shadows : {-100.0f, -33.3f, 4.9f, 5.0f, 6.0f, 40.0f, 100.0f})
        EXPECT_NEAR(model::blackPointOf(model::blacksFromOldShadows(shadows)), shadows, 1e-4f);
}

TEST(EditState, CustomWhiteBalanceComparesNumbers)
{
    const model::WhiteBalance a{{{5000.0f, 10.0f}}}, b{{{5000.0f, 11.0f}}};
    EXPECT_EQ(a, a);
    EXPECT_NE(a, b);
}

TEST(EditState, CustomWhiteBalanceAlwaysHasNumbers)
{
    EXPECT_FALSE(std::is_default_constructible_v<model::WhiteBalance::Custom>);
}

TEST(EditPatch, HoldsOnlyTheValuesThatWereSet)
{
    model::EditPatch patch;
    patch.values[model::param::exposure] = 0.5f;
    patch.values[model::param::exposure] = 0.7f;
    patch.values[model::param::tone_curve] = color::ToneCurve{{{0.0f, 0.0f}, {1.0f, 1.0f}}};
    EXPECT_EQ(patch.values.size(), 2u);
    EXPECT_EQ(std::get<float>(patch.values.at(model::ParamId::exposure)), 0.7f);
    EXPECT_FALSE(patch.values.contains(model::param::shadows));

    model::EditPatch other = patch;
    EXPECT_EQ(patch, other);
    std::get<color::ToneCurve>(other.values[model::param::tone_curve]).points[1].y() = 0.9f;
    EXPECT_NE(patch, other);
}

TEST(PhotoId, RawAndJpegOfOneNameAreTwoPhotos)
{
    const model::PhotoId raw{"D:/photos/IMG_1.CR2"}, jpeg{"D:/photos/IMG_1.JPG"};
    EXPECT_NE(raw, jpeg);
    EXPECT_EQ((std::set<model::PhotoId>{raw, jpeg, raw}).size(), 2u);
}

TEST(Interfaces, PhotoSourceCanBeFaked)
{
    FakeSource fake;
    model::PhotoSource & source = fake;
    const auto info = source.readInfo({"a.CR2"});
    ASSERT_TRUE(info);
    EXPECT_EQ(info->sensor.size, (model::Size{4, 2}));
    EXPECT_FALSE(info->as_shot_neutral);
    EXPECT_EQ(info->own_profiles.size(), 1u);
    EXPECT_TRUE(info->own_profile_is_approximate);
    EXPECT_EQ(info->metadata.make, "Canon");
    EXPECT_EQ(info->metadata.model, "Canon EOS 77D");
    EXPECT_EQ(info->metadata.picture_style, "Neutral");
    EXPECT_FALSE(model::Metadata().picture_style);
    EXPECT_EQ(source.readSensorData({"a.CR2"})->size(), 16u);
    EXPECT_EQ(source.readInfo({"a.txt"}).error().code, model::ErrorCode::Unsupported);
    EXPECT_EQ(source.readPreview({"a.CR2"}, 800).error().code, model::ErrorCode::NotFound);
}

TEST(Interfaces, RendererCanBeFaked)
{
    FakeRenderer fake;
    model::Renderer & renderer = fake;
    model::RenderRequest request;
    request.photo = {"a.CR2"};
    request.state = std::make_shared<const model::EditState>();
    request.output_size = {900, 600};
    renderer.render(request, [&](model::Result<model::RenderResult> result) {
        EXPECT_EQ(result.error().code, model::ErrorCode::InvalidValue);
    });
    request.profile = std::make_shared<const color::CameraProfile>();
    request.white_balance.setTempTint(5000.0f, 10.0f);
    EXPECT_EQ(request.region, (model::Rect{0.0f, 0.0f, 1.0f, 1.0f}));

    int calls = 0;
    renderer.render(request, [&](model::Result<model::RenderResult> result) {
        ++calls;
        ASSERT_TRUE(result);
        EXPECT_EQ(result->image.size, (model::Size{900, 600}));
        EXPECT_FALSE(result->statistics);
    });
    renderer.probe({"a.CR2"}, {0.5f, 0.5f}, 0.01f, [&](model::Result<Eigen::Vector3f> colour) {
        ++calls;
        EXPECT_EQ(colour.error().code, model::ErrorCode::GpuFailure);
    });
    EXPECT_EQ(calls, 2);
}

TEST(Interfaces, AnalysisCanBeFaked)
{
    FakeAnalysis fake;
    model::Analysis & analysis = fake;
    EXPECT_TRUE(analysis.analyse({"a.CR2"})->estimated_neutral);
}
