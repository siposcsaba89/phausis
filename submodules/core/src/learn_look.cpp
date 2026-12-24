#include <memory>
#include <utility>
#include "core/looks.h"
#include "exceptions.h"
#include "look_request.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
struct Learned
{
    LearnedLook look;
    std::vector<std::string> cameras;
};

model::Result<Learned> learn(model::LookFitter & fitter, const LookSources & sources, const LookPhotos & photos,
    const std::atomic<bool> & stop, const std::function<void(float)> & report)
{
    const auto chosen = chooseLookPhotos(sources, photos, stop);
    if (!chosen)
        return std::unexpected(chosen.error());
    return fitter.fit(chosen->request, stop, [&](const model::LookProgress & progress) { report(progress.share); })
        .transform([&](model::LookReport && fitted) {
            return Learned{{chosen->found, std::move(fitted)}, chosen->request.cameras};
        });
}

void saveLook(Workspace & workspace, JobStep step, Learned learned)
{
    if (!step.startWriting())
        return;
    model::NewLook look{*learned.look.report.look, std::move(learned.cameras), int32_t(learned.look.report.scenes.size()),
        learned.look.report.error.mean};
    const std::shared_ptr<model::LookLibrary> looks = workspace.services().looks;
    const auto saved = workspace.onMainThread<model::Result<model::SavedLook>>(
        [&workspace, looks, step, learned = std::move(learned.look)](model::Result<model::SavedLook> result) mutable {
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

void startStep(Workspace & workspace, const LookPhotos & photos, JobStep step)
{
    const Services & services = workspace.services();
    const auto finish = workspace.onMainThread<model::Result<Learned>>(
        [&workspace, step](model::Result<Learned> learned) mutable {
            if (!learned)
                step.finish(std::unexpected(learned.error()));
            else if (!learned->look.report.look)
                step.finish(JobResult{.learned = std::make_shared<const LearnedLook>(std::move(learned->look))});
            else
                saveLook(workspace, step, std::move(*learned));
        });
    const auto report = workspace.onMainThread<float>([step](float share) mutable { step.report(share); });
    const auto & workers = services.background ? services.background : services.workers;
    workers->run(WorkKind::Load, [fitter = services.look_fitter, sources = LookSources{services.source, services.disk, services.looks}, photos, stop = step.stopFlag(), report, finish] {
        finish(withoutExceptions([&] { return learn(*fitter, sources, photos, *stop, report); }));
    });
}
}

model::Result<uint64_t> startLearningLook(Workspace & workspace, LookPhotos photos)
{
    const Services & services = workspace.services();
    if (!services.look_fitter || !services.looks || !services.disk)
        return std::unexpected(model::Error{model::ErrorCode::Unsupported, "this program cannot learn looks"});
    if (photos.photos.empty() == !photos.folder)
        return std::unexpected(model::Error{model::ErrorCode::InvalidValue, "either photos or a folder is needed"});
    if (workspace.jobs().isRunning(JobKind::LearnLook))
        return std::unexpected(model::Error{model::ErrorCode::Busy, "another look is being learned"});
    const fs::path place = photos.folder ? *photos.folder : photos.photos.front().path.parent_path();
    return workspace.jobs().start(JobKind::LearnLook, {{place}},
        [&workspace, photos = std::move(photos)](JobStep step) { startStep(workspace, photos, std::move(step)); });
}
}
