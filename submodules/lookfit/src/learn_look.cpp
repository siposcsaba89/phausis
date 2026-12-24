#include "learn_look.h"

#include <algorithm>
#include <mutex>
#include "scene_groups.h"
#include "statistics.h"

namespace lookfit
{
namespace
{
const size_t MIN_SCENES = 3;
const size_t MIN_AFTER_EXTREME = 5;
const float EXTREME_ERROR = 8.0f;
const float EXTREME_RATIO = 3.0f;
const float PHOTOS_SHARE = 0.4f;
const float FIRST_FIT_SHARE = 0.35f;

class ProgressReport
{
public:
    ProgressReport(const model::LookProgressFunction & function, model::LookStep step, size_t total, float begin, float share) :
        m_function(function), m_step(step), m_total(total), m_begin(begin), m_share(share)
    {
    }

    void finishOne()
    {
        const std::lock_guard lock(m_mutex);
        ++m_done;
        if (m_function)
            m_function({m_step, m_done, m_total, m_begin + m_share * float(m_done) / float(m_total)});
    }
private:
    const model::LookProgressFunction & m_function;
    model::LookStep m_step;
    size_t m_total;
    float m_begin, m_share;
    std::mutex m_mutex;
    size_t m_done = 0;
};

model::Error stopped()
{
    return {model::ErrorCode::Cancelled, "learning the look was stopped"};
}

/// Moves photos of the same scene and unusable ones to the list of skipped photos.
LearnedLooks prepare(model::PhotoSource & source, const model::LookRequest & request, const Parallel & parallel,
    const std::atomic<bool> & stop, const model::LookProgressFunction & progress)
{
    const size_t count = request.photos.size();
    std::vector<std::expected<PreparedPhoto, model::SkipReason>> results(count);
    ProgressReport report(progress, model::LookStep::ComparePhotos, count, 0.0f, PHOTOS_SHARE);
    parallel(count, [&](size_t i) {
        if (stop)
            return;
        results[i] = preparePhoto(source, request.photos[i], request, stop);
        report.finishOne();
    });

    LearnedLooks learned;
    if (stop)
        return learned;
    std::vector<PreparedPhoto> photos;
    for (size_t i = 0; i < count; ++i)
        if (results[i])
            photos.push_back(std::move(*results[i]));
        else
            learned.skipped.push_back({request.photos[i], results[i].error()});
    for (const std::vector<size_t> & group : groupScenes(photos))
    {
        learned.scenes.push_back(std::move(photos[group.front()]));
        for (size_t i = 1; i < group.size(); ++i)
            learned.skipped.push_back({photos[group[i]].photo, model::SkipReason::SameScene});
    }
    return learned;
}

std::vector<bool> findExtreme(const std::vector<SceneErrors> & errors)
{
    std::vector<float> lowest;
    for (const SceneErrors & error : errors)
        lowest.push_back(std::min(error.matrix.mean, error.stage.mean));
    const float limit = std::max(EXTREME_ERROR, EXTREME_RATIO * median(lowest));
    std::vector<bool> is_extreme;
    for (const float error : lowest)
        is_extreme.push_back(error > limit);
    const size_t left = size_t(std::ranges::count(is_extreme, false));
    return left >= MIN_AFTER_EXTREME ? is_extreme : std::vector<bool>(errors.size(), false);
}
}

model::Result<LearnedLooks> learnLooks(model::PhotoSource & source, const model::LookRequest & request,
    const Parallel & parallel, const std::atomic<bool> & stop, const model::LookProgressFunction & progress)
{
    LearnedLooks learned = prepare(source, request, parallel, stop, progress);
    if (stop)
        return std::unexpected(stopped());
    if (learned.scenes.size() < MIN_SCENES)
        return learned;

    const auto test = [&](float begin, float share) {
        ProgressReport report(progress, model::LookStep::CalculateLook, learned.scenes.size() + 1, begin, share);
        learned.tested = fitAndTest(learned.scenes, request.present_look, parallel, stop, [&] { report.finishOne(); });
        return learned.tested.has_value();
    };
    if (!test(PHOTOS_SHARE, FIRST_FIT_SHARE))
        return std::unexpected(stopped());

    const std::vector<bool> is_extreme = findExtreme(learned.tested->errors);
    if (std::ranges::find(is_extreme, true) == is_extreme.end())
        return learned;
    std::vector<PreparedPhoto> kept;
    for (size_t i = 0; i < learned.scenes.size(); ++i)
        if (is_extreme[i])
            learned.skipped.push_back({learned.scenes[i].photo, model::SkipReason::Extreme});
        else
            kept.push_back(std::move(learned.scenes[i]));
    learned.scenes = std::move(kept);
    if (!test(PHOTOS_SHARE + FIRST_FIT_SHARE, 1.0f - PHOTOS_SHARE - FIRST_FIT_SHARE))
        return std::unexpected(stopped());
    return learned;
}
}
