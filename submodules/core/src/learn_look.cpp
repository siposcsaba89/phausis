#include <iterator>
#include <memory>
#include <ranges>
#include <utility>
#include "core/looks.h"
#include "exceptions.h"
#include "look_photos.h"
#include <model/append.h>

namespace fs = std::filesystem;

namespace core
{
namespace
{
constexpr float SURVEY_SHARE = 0.1f;
constexpr float SMALLEST_STEP = 0.01f;

struct LookNews
{
    float share;
    JobStage stage;
};

JobActivity activityOf(model::LookStep step)
{
    switch (step)
    {
    case model::LookStep::SurveyPhotos: return JobActivity::SurveyPhotos;
    case model::LookStep::ComparePhotos: return JobActivity::ComparePhotos;
    case model::LookStep::CalculateLook: return JobActivity::CalculateLook;
    }
    std::unreachable();
}

/// What the work on another thread needs. It must not hold the workers, because they cannot end on their own thread.
struct LookWork
{
    std::shared_ptr<model::LookFitter> fitter;
    std::shared_ptr<model::LookLibrary> looks;
    std::shared_ptr<FileSystem> disk;
    LookPhotos photos;
    std::shared_ptr<const std::atomic<bool>> stop;
    std::function<void(LookNews)> report;

    /// Leaves out steps that nobody sees, because there can be thousands of photos.
    model::LookProgressFunction progress(float begin, float share) const
    {
        return [this, begin, share, last = -1.0f](const model::LookProgress & progress) mutable {
            const bool is_counted_alone = progress.total <= model::LookRequest::MAX_PHOTOS;
            if (!is_counted_alone && progress.share < last + SMALLEST_STEP && progress.share < 1.0f)
                return;
            last = progress.share;
            report({begin + share * progress.share, {activityOf(progress.step), progress.done, progress.total}});
        };
    }
};

model::Result<CheckedLookPhotos> checkPhotos(const LookWork & work, float share)
{
    auto photos = findLookPhotos(*work.disk, work.photos, *work.stop);
    if (!photos)
        return std::unexpected(photos.error());
    const size_t found = photos->size();
    return work.fitter->survey({std::move(*photos), work.looks->store()->sameCameras()}, *work.stop, work.progress(0.0f, share))
        .transform([&](model::LookSurvey && survey) { return CheckedLookPhotos{found, std::move(survey)}; });
}

model::Result<LearnedLook> learn(const LookWork & work, const LookWish & wish)
{
    auto checked = checkPhotos(work, SURVEY_SHARE);
    if (!checked)
        return std::unexpected(checked.error());
    LearnedLook learned{checked->found};
    if (const model::LookGroup * group = chooseGroup(checked->survey, wish))
    {
        learned.group = *group;
        model::LookRequest request{group->chosen, group->cameras, group->picture_style};
        const auto present = work.looks->store()->list(group->cameras.front());
        if (const auto * start = color::findStartProfile(present, group->picture_style))
        {
            learned.present = *start;
            request.present_look = work.looks->find(start->id);
        }
        auto report = work.fitter->fit(request, *work.stop, work.progress(SURVEY_SHARE, 1.0f - SURVEY_SHARE));
        if (!report)
            return std::unexpected(report.error());
        learned.report = std::move(*report);
    }
    else
        learned.report.refusal = "there are no suitable photos of this camera in this style";
    model::append(learned.report.skipped, checked->survey.skipped);
    return learned;
}

void saveLook(Workspace & workspace, JobStep step, LearnedLook learned, std::string label)
{
    if (!step.startWriting())
        return;
    model::NewLook look{*learned.report.look, learned.group->cameras, int32_t(learned.report.scenes.size()), learned.report.error.mean,
        std::move(label)};
    const std::shared_ptr<model::LookLibrary> looks = workspace.services().looks;
    const auto saved = workspace.onMainThread<model::Result<model::SavedLook>>(
        [&workspace, looks, step, learned = std::move(learned)](model::Result<model::SavedLook> result) mutable {
            workspace.setProfileStore(looks->store());
            step.finish(std::move(result).transform([&](model::SavedLook && look) {
                learned.saved = std::move(look);
                return JobResult{.learned = std::make_shared<const LearnedLook>(std::move(learned))};
            }));
        });
    workspace.services().workers->run(WorkKind::Save, [looks, look = std::move(look), saved] {
        saved(withoutExceptions([&] { return looks->add(look); }));
    });
}

/// The work runs on a worker and next on the main thread.
template <typename T>
model::Result<uint64_t> startJob(Workspace & workspace, JobKind kind, LookPhotos photos,
    std::function<model::Result<T>(const LookWork &)> work, std::function<void(JobStep, T)> next)
{
    const Services & services = workspace.services();
    if (!services.look_fitter || !services.looks || !services.disk)
        return std::unexpected(model::Error{model::ErrorCode::Unsupported, "this program cannot learn looks"});
    if (photos.photos.empty() == !photos.folder)
        return std::unexpected(model::Error{model::ErrorCode::InvalidValue, "either photos or a folder is needed"});
    if (workspace.jobs().isRunning(JobKind::LearnLook) || workspace.jobs().isRunning(JobKind::CheckLookPhotos))
        return std::unexpected(model::Error{model::ErrorCode::Busy, "photos for a look are being read already"});
    const fs::path place = photos.folder ? *photos.folder : photos.photos.front().path.parent_path();
    return workspace.jobs().start(kind, {{place}}, [&workspace, photos = std::move(photos), work = std::move(work),
        next = std::move(next)](JobStep step) {
        const Services & services = workspace.services();
        const auto finish = workspace.onMainThread<model::Result<T>>([step, next](model::Result<T> result) mutable {
            if (result)
                next(step, std::move(*result));
            else
                step.finish(std::unexpected(result.error()));
        });
        const auto report = workspace.onMainThread<LookNews>([step](LookNews news) mutable { step.report(news.share, news.stage); });
        const auto & workers = services.background ? services.background : services.workers;
        workers->run(WorkKind::Load, [work, finish,
            data = LookWork{services.look_fitter, services.looks, services.disk, photos, step.stopFlag(), report}] {
            finish(withoutExceptions([&] { return work(data); }));
        });
    });
}
}

model::Result<uint64_t> startCheckingLookPhotos(Workspace & workspace, LookPhotos photos)
{
    return startJob<CheckedLookPhotos>(workspace, JobKind::CheckLookPhotos, std::move(photos),
        [](const LookWork & work) { return checkPhotos(work, 1.0f); },
        [](JobStep step, CheckedLookPhotos checked) {
            step.finish(JobResult{.checked = std::make_shared<const CheckedLookPhotos>(std::move(checked))});
        });
}

model::Result<uint64_t> startLearningLook(Workspace & workspace, LookPhotos photos, LookWish wish)
{
    return startJob<LearnedLook>(workspace, JobKind::LearnLook, std::move(photos),
        [wish](const LookWork & work) { return learn(work, wish); },
        [&workspace, label = wish.label](JobStep step, LearnedLook learned) {
            if (learned.report.look)
                saveLook(workspace, std::move(step), std::move(learned), label);
            else
                step.finish(JobResult{.learned = std::make_shared<const LearnedLook>(std::move(learned))});
        });
}
}
