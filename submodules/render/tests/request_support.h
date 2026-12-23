#pragma once

#include <chrono>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <gtest/gtest.h>
#include <model/photo.h>
#include <model/render.h>

using model::ErrorCode;
using model::OutputFormat;
using model::Priority;
using namespace std::chrono_literals;

inline std::shared_ptr<color::CameraProfile> testProfile()
{
    auto profile = std::make_shared<color::CameraProfile>();
    Eigen::Matrix3f camera;
    camera << 0.70f, -0.15f, -0.05f, -0.45f, 1.25f, 0.20f, -0.08f, 0.20f, 0.60f;
    profile->T_ColorMatrices = {camera, camera};
    profile->T_CameraCalibrations = {Eigen::Matrix3f::Identity(), Eigen::Matrix3f::Identity()};
    profile->T_AB = Eigen::Matrix3f::Identity();
    profile->calibration_temperatures = {2850.0f, 6500.0f};
    profile->total_baseline_exposure = 0.0f;
    return profile;
}

inline color::HueSatMap testTable(uint32_t hues, uint32_t saturations, uint32_t values)
{
    color::HueSatMap map{hues, saturations, values, saturations, hues * saturations};
    for (uint32_t i = 0; i < hues * saturations * values; ++i)
        map.deltas.push_back({float(i % 13) - 6.0f, 0.8f + 0.05f * float(i % 7), 0.9f + 0.04f * float(i % 5), 0.0f});
    return map;
}

inline const model::LensCorrections NO_LENS{false, false, false};
inline const model::Detail NO_DETAIL{model::NoiseReduction::Off, 0.0f, 0.0f, 0.0f, false};

inline model::RenderRequest request(const model::PhotoId & photo, model::Size size = {60, 40},
    Priority priority = Priority::VisiblePreview)
{
    model::RenderRequest request;
    request.photo = photo;
    auto state = std::make_shared<model::EditState>();
    state->detail = NO_DETAIL;
    state->lens = NO_LENS;
    request.state = state;
    request.profile = testProfile();
    request.white_balance = {5000.0f, 0.0f};
    request.output_size = size;
    request.priority = priority;
    return request;
}

template <typename T>
class Answer
{
public:
    std::function<void(model::Result<T>)> done()
    {
        return [this](model::Result<T> result) { m_promise.set_value(std::move(result)); };
    }
    bool isThere(std::chrono::milliseconds wait = 0ms)
    {
        return m_future.wait_for(wait) == std::future_status::ready;
    }
    const model::Result<T> & get()
    {
        if (!isThere(20s))
            throw std::runtime_error("no answer");
        return m_future.get();
    }
    bool succeeded() { return get().has_value(); }
    ErrorCode error() { return get().has_value() ? throw std::runtime_error("no error") : get().error().code; }
private:
    std::promise<model::Result<T>> m_promise;
    std::shared_future<model::Result<T>> m_future = m_promise.get_future().share();
};

using ImageAnswer = Answer<model::RenderResult>;
using ColourAnswer = Answer<Eigen::Vector3f>;

class TestSource : public model::PhotoSource
{
public:
    void add(const model::PhotoId & photo, model::PhotoInfo info, std::vector<std::byte> samples)
    {
        const std::lock_guard lock(m_mutex);
        m_photos[photo] = {std::move(info), std::move(samples)};
    }
    /// Reading the photo waits until the promise is kept.
    void block(const model::PhotoId & photo, std::shared_future<void> until)
    {
        const std::lock_guard lock(m_mutex);
        m_blocked[photo] = std::move(until);
    }
    void fail(const model::PhotoId & photo, std::optional<model::Error> error)
    {
        const std::lock_guard lock(m_mutex);
        m_errors[photo] = std::move(error);
    }
    int reads(const model::PhotoId & photo) const
    {
        const std::lock_guard lock(m_mutex);
        const auto it = m_reads.find(photo);
        return it == m_reads.end() ? 0 : it->second;
    }
    int allReads() const
    {
        const std::lock_guard lock(m_mutex);
        int sum = 0;
        for (const auto & [photo, count] : m_reads)
            sum += count;
        return sum;
    }

    model::Result<model::PhotoInfo> readInfo(const model::PhotoId & photo) override
    {
        std::shared_future<void> until;
        {
            const std::lock_guard lock(m_mutex);
            ++m_reads[photo];
            if (const auto it = m_blocked.find(photo); it != m_blocked.end())
                until = it->second;
        }
        if (until.valid())
            until.wait();
        const std::lock_guard lock(m_mutex);
        if (const auto it = m_errors.find(photo); it != m_errors.end() && it->second)
            return std::unexpected(*it->second);
        const auto it = m_photos.find(photo);
        if (it == m_photos.end())
            return std::unexpected(model::Error{ErrorCode::NotFound, "no such photo"});
        return it->second.first;
    }
    model::Result<std::vector<std::byte>> readSensorData(const model::PhotoId & photo) override
    {
        const std::lock_guard lock(m_mutex);
        return m_photos.at(photo).second;
    }
    model::Result<model::Image> readPreview(const model::PhotoId &, int32_t) override
    {
        return std::unexpected(model::Error{ErrorCode::Unsupported, "not needed"});
    }
private:
    mutable std::mutex m_mutex;
    std::map<model::PhotoId, std::pair<model::PhotoInfo, std::vector<std::byte>>> m_photos;
    std::map<model::PhotoId, std::shared_future<void>> m_blocked;
    std::map<model::PhotoId, std::optional<model::Error>> m_errors;
    std::map<model::PhotoId, int> m_reads;
};

inline model::PhotoInfo testInfo(int32_t width, int32_t height)
{
    model::PhotoInfo info;
    info.own_profiles = {*testProfile()};
    info.sensor.size = {width, height};
    info.sensor.mosaic.pattern = color::MosaicInfo::PATTERN_RGGB;
    info.sensor.mosaic.data_format = color::SampleType::UInt16;
    info.sensor.linearization.black_level = 512.0f;
    info.sensor.linearization.white_level = 16000.0f;
    info.sensor.linearization.active_area = {0, 0, width, height};
    return info;
}
