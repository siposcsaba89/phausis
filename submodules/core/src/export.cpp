#include "core/export.h"

#include <functional>
#include <memory>
#include <set>
#include <utility>
#include "exceptions.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
using Rendered = model::Result<model::RenderResult>;
using Written = model::Result<fs::path>;
/// The photos of the job and the files it has written.
using Keep = std::shared_ptr<std::set<fs::path>>;

void write(Workspace & workspace, const ExportOptions & options, const Keep & keep, JobStep step, Rendered rendered)
{
    if (!rendered)
        return step.finish(std::unexpected(rendered.error()));
    if (!step.startWriting())
        return;
    const ExportTarget target{options.folder, step.photo().path.stem(), options.replace};
    const auto finish = workspace.onMainThread<Written>([step, detail_skipped = rendered->detail_skipped](Written file) mutable {
        step.finish(file.transform([&](const fs::path & path) { return JobResult{.file = path, .detail_skipped = detail_skipped}; }));
    });
    const Services & services = workspace.services();
    services.workers->run(WorkKind::Save, [writer = services.writer, exports = services.exports,
        image = std::make_shared<const model::Image>(std::move(rendered->image)), options = options.image, target, keep, finish] {
        finish(withoutExceptions([&]() -> Written {
            const Written file = exports->write(*writer, *image, options, target, *keep);
            if (file)
                keep->insert(*file);
            return file;
        }));
    });
}

void exportPhoto(Workspace & workspace, const ExportOptions & options, const Keep & keep, JobStep step)
{
    const auto request = std::make_shared<model::RenderRequest>();
    const auto metadata = std::make_shared<model::Metadata>();
    workspace.submit({step.photo()}, [request, metadata, longest_side = options.longest_side,
        is_tiff = std::holds_alternative<model::TiffOptions>(options.image)](Command & command) {
        const Document & document = command.document();
        if (document.isOnlyShown())
            return command.finish(std::unexpected(document.checkEditable().error()));
        *request = document.imageRequest({}, longest_side, model::Priority::Export);
        if (is_tiff)
            request->format = model::OutputFormat::Rgb16;
        *metadata = document.info().metadata;
        command.finish(CommandResult{false, document.revision()});
    }, [&workspace, options = ExportOptions(options), keep, step, request, metadata](const model::Result<CommandResult> & loaded) mutable {
        if (!loaded)
            return step.finish(std::unexpected(loaded.error()));
        if (!step.isWanted())
            return;
        std::visit([&](auto & image) {
            image.srgb_profile = true;
            image.metadata = *metadata;
        }, options.image);
        workspace.renderer().render(std::move(*request), workspace.onMainThread<Rendered>(
            [&workspace, options, keep, step](Rendered rendered) {
                write(workspace, options, keep, step, std::move(rendered));
            }));
    });
}
}

model::Result<uint64_t> startExport(Workspace & workspace, std::vector<model::PhotoId> photos, ExportOptions options)
{
    if (!workspace.services().writer || !workspace.services().exports)
        return std::unexpected(model::Error{model::ErrorCode::Unsupported, "this program cannot export images"});
    const auto keep = std::make_shared<std::set<fs::path>>();
    for (const model::PhotoId & photo : photos)
        keep->insert(photo.path);
    return workspace.jobs().start(JobKind::Export, std::move(photos),
        [&workspace, options = std::move(options), keep](JobStep step) {
            exportPhoto(workspace, options, keep, std::move(step));
        });
}
}
