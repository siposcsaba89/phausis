#include "lookfit/camera_look_fitter.h"

#include <utility>
#include "learn_look.h"
#include "photo_survey.h"

namespace lookfit
{
CameraLookFitter::CameraLookFitter(std::shared_ptr<model::PhotoSource> source, Parallel parallel) :
    m_source(std::move(source)), m_parallel(std::move(parallel))
{
    if (!m_parallel)
        m_parallel = [](size_t count, const std::function<void(size_t)> & function) {
            for (size_t i = 0; i < count; ++i)
                function(i);
        };
}

model::Result<model::LookSurvey> CameraLookFitter::survey(const model::LookSurveyRequest & request, const std::atomic<bool> & stop,
    const model::LookProgressFunction & progress)
{
    return surveyPhotos(*m_source, request, m_parallel, stop, progress);
}

model::Result<model::LookReport> CameraLookFitter::fit(const model::LookRequest & request, const std::atomic<bool> & stop,
    const model::LookProgressFunction & progress)
{
    if (request.photos.size() > model::LookRequest::MAX_PHOTOS)
        return std::unexpected(model::Error{model::ErrorCode::InvalidValue, "too many photos to learn a look from"});
    const auto learned = learnLooks(*m_source, request, m_parallel, stop, progress);
    if (!learned)
        return std::unexpected(learned.error());
    return makeReport(*learned, request);
}
}
