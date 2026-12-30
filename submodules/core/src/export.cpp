#include "core/export.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <set>
#include <utility>
#include "exceptions.h"
#include "file_names.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
const size_t MOST_AT_ONCE = 2; /// a third one saves no time

using Rendered = model::Result<model::RenderResult>;
using Written = model::Result<fs::path>;
/// The photos of the job and the files it has written.
using Keep = std::shared_ptr<std::set<fs::path>>;
using States = std::shared_ptr<const KeptStates>;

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
        finish(withoutExceptions([&] { return exports->write(*writer, *image, options, target, *keep); }));
    });
}

void exportPhoto(Workspace & workspace, const ExportOptions & options, const Keep & keep, const States & states, JobStep step)
{
    const auto request = std::make_shared<model::RenderRequest>();
    const auto metadata = std::make_shared<model::Metadata>();
    workspace.submit({step.photo()}, [request, metadata, states, longest_side = options.longest_side,
        colours = options.colours, is_tiff = std::holds_alternative<model::TiffOptions>(options.image)](Command & command) {
        const Document & document = command.document();
        if (document.isOnlyShown())
            return command.finish(std::unexpected(document.checkEditable().error()));
        *request = document.imageRequest({}, longest_side, model::Priority::Export, states->of(document.photo()));
        if (is_tiff)
            request->format = model::OutputFormat::Rgb16;
        request->colours = colours;
        *metadata = document.info().metadata;
        command.finish(CommandResult{false, document.revision()});
    }, [&workspace, options = ExportOptions(options), keep, step, request, metadata](const model::Result<CommandResult> & loaded) mutable {
        if (!loaded)
            return step.finish(std::unexpected(loaded.error()));
        if (!step.isWanted())
            return;
        std::visit([&](auto & image) {
            image.colours = options.colours;
            image.metadata = *metadata;
        }, options.image);
        workspace.renderer().render(std::move(*request), workspace.onMainThread<Rendered>(
            [&workspace, options, keep, step](Rendered rendered) {
                write(workspace, options, keep, step, std::move(rendered));
            }));
    });
}

bool haveDifferentNames(const std::vector<model::PhotoId> & photos)
{
    std::set<fs::path::string_type> names;
    return std::ranges::all_of(photos, [&](const model::PhotoId & photo) { return names.insert(nameKey(photo.path.stem())).second; });
}
}

model::Result<uint64_t> startExport(Workspace & workspace, std::vector<model::PhotoId> photos, ExportOptions options)
{
    if (!workspace.services().writer || !workspace.services().exports)
        return std::unexpected(model::Error{model::ErrorCode::Unsupported, "this program cannot export images"});
    if (options.colours == color::OutputSpace::ProPhoto && !std::holds_alternative<model::TiffOptions>(options.image))
        return std::unexpected(model::Error{model::ErrorCode::InvalidValue, "ProPhoto RGB needs the format tiff"});
    const auto keep = std::make_shared<std::set<fs::path>>();
    for (const model::PhotoId & photo : photos)
        keep->insert(photo.path);
    const States states = workspace.keepStates(photos);
    // Photos with the same name take their turns, so that each always gets the same number.
    const size_t most = haveDifferentNames(photos) ? MOST_AT_ONCE : 1;
    return workspace.jobs().start(JobKind::Export, std::move(photos),
        [&workspace, options = std::move(options), keep, states, most](JobStep step) {
            step.setAtOnce(workspace.renderer().hasLittleMemory() ? 1 : most);
            exportPhoto(workspace, options, keep, states, std::move(step));
        });
}
}
