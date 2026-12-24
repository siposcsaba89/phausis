#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <model/look_fit.h>

namespace lookfit
{
/// Calls the function with 0 to count - 1, in any order and on any threads, and returns when all calls have returned.
using Parallel = std::function<void(size_t count, const std::function<void(size_t)> & function)>;

/// Works on the CPU. Several threads can use one object if they can use the source.
class CameraLookFitter : public model::LookFitter
{
public:
    /// Without the second argument everything runs on the calling thread.
    explicit CameraLookFitter(std::shared_ptr<model::PhotoSource> source, Parallel parallel = {});

    model::Result<model::LookSurvey> survey(const model::LookSurveyRequest & request, const std::atomic<bool> & stop,
        const model::LookProgressFunction & progress) override;
    model::Result<model::LookReport> fit(const model::LookRequest & request, const std::atomic<bool> & stop,
        const model::LookProgressFunction & progress) override;
private:
    std::shared_ptr<model::PhotoSource> m_source;
    Parallel m_parallel;
};
}
