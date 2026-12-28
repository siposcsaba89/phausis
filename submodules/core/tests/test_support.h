#pragma once

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <gtest/gtest.h>
#include <color/camera_look.h>
#include <color/profile_store.h>
#include <core/document.h>
#include <model/render.h>
#include "test_path.h"

namespace param = model::param;
using core::Actor;
using core::CommitResult;
using core::Operation;
using model::ErrorCode;

inline color::CameraProfile cameraProfile(const Eigen::Vector3f & daylight_neutral = {0.5f, 1.0f, 0.7f})
{
    color::CameraProfile profile;
    const Eigen::Matrix3f forward = color::forwardMatrixFromSrgb(Eigen::Matrix3f::Identity());
    profile.calibration_temperatures = {3000.0f, 6500.0f};
    profile.T_ColorMatrices = {color::colorMatrixFromForward(forward, 3000.0f, {0.8f, 1.0f, 0.4f}),
                               color::colorMatrixFromForward(forward, 6500.0f, daylight_neutral)};
    profile.T_ForwardMatrices = {forward, forward};
    profile.T_CameraCalibrations = {Eigen::Matrix3f::Identity(), Eigen::Matrix3f::Identity()};
    profile.T_AB = Eigen::Matrix3f::Identity();
    profile.total_baseline_exposure = 0.0f;
    return profile;
}

class FakeStore : public color::ProfileStore
{
public:
    FakeStore & add(color::ProfileInfo info, color::CameraProfile profile = cameraProfile())
    {
        m_profiles.push_back({std::move(info), std::move(profile)});
        return *this;
    }
    std::vector<color::ProfileInfo> list(const std::string & camera_model) const override
    {
        std::vector<color::ProfileInfo> result;
        if (camera_model == "Canon EOS 77D")
            for (const auto & profile : m_profiles)
                result.push_back(profile.first);
        return result;
    }
    std::expected<color::CameraProfile, std::string> build(const color::ProfileId & id,
        const color::CameraProfile & calibration) const override
    {
        EXPECT_EQ(color::contentId(calibration), color::contentId(cameraProfile()));
        for (const auto & [info, profile] : m_profiles)
            if (info.id == id && !profile.T_ColorMatrices.empty())
                return profile;
        return std::unexpected("cannot be read");
    }
private:
    std::vector<std::pair<color::ProfileInfo, color::CameraProfile>> m_profiles;
};

inline const color::ProfileInfo STANDARD{{"Standard look", 1}, "Standard", "Standard", false, true};
inline const color::ProfileInfo NEUTRAL{{"Neutral look", 1}, "Neutral", "Neutral", false, false};

inline std::shared_ptr<const FakeStore> store(const std::vector<color::ProfileInfo> & profiles = {STANDARD, NEUTRAL})
{
    auto result = std::make_shared<FakeStore>();
    for (const color::ProfileInfo & profile : profiles)
        result->add(profile);
    return result;
}

inline model::PhotoInfo photoInfo()
{
    model::PhotoInfo info;
    info.as_shot_neutral = Eigen::Vector3f(0.65f, 1.0f, 0.55f);
    info.own_profiles = {cameraProfile()};
    info.own_profile_is_approximate = true;
    info.sensor.linearization.active_area = {0, 0, 6000, 4000};
    info.metadata.make = "Canon";
    info.metadata.model = "Canon EOS 77D";
    return info;
}

inline std::unique_ptr<core::Document> document(model::PhotoInfo info = photoInfo(),
    std::shared_ptr<const color::ProfileStore> profiles = store())
{
    return core::Document::create({testPath("D:/photos/IMG_1.CR2")}, std::move(info), std::move(profiles)).value();
}

inline CommitResult change(core::Document & photo, model::ParamId id, const model::ParamValue & value,
    Actor actor = Actor::User)
{
    return photo.apply({{{id, value}}}, id, actor).value();
}

inline std::vector<float> exposures(const core::Document & photo)
{
    std::vector<float> result;
    for (const core::HistoryEntry & entry : photo.history().entries())
        result.push_back(entry.state->tone.exposure);
    return result;
}

class FakeRenderer : public model::Renderer
{
public:
    void render(model::RenderRequest request, RenderDone done) override
    {
        requests.push_back(std::move(request));
        done(model::RenderResult{});
    }
    void probe(const model::PhotoId &, model::Point, float, ProbeDone done) override
    {
        done(Eigen::Vector3f(1.0f, 1.0f, 1.0f));
    }

    std::vector<model::RenderRequest> requests;
};
