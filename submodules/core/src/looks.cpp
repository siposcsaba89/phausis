#include "core/looks.h"

#include <memory>
#include <utility>
#include "exceptions.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
template <typename T>
void runOnLooks(Workspace & workspace, std::function<model::Result<T>(model::LookLibrary &)> work, LookDone<T> done)
{
    const auto answer = std::make_shared<std::optional<model::Result<T>>>();
    workspace.submit({}, [&workspace, work = std::move(work), answer](Command & command) {
        const std::shared_ptr<model::LookLibrary> looks = workspace.services().looks;
        if (!looks)
            return command.finish(std::unexpected(model::Error{model::ErrorCode::Unsupported, "this program has no looks"}));
        const auto resume = command.continueWith<model::Result<T>>([&workspace, looks, answer](Command & command, model::Result<T> result) {
            workspace.setProfileStore(looks->store());
            *answer = std::move(result);
            command.finish(CommandResult());
        });
        workspace.services().workers->run(WorkKind::Save, [looks, work, resume] {
            resume(withoutExceptions([&] { return work(*looks); }));
        });
    }, [answer, done = std::move(done)](const model::Result<CommandResult> & result) {
        if (done)
            done(result ? std::move(**answer) : model::Result<T>(std::unexpected(result.error())));
    });
}
}

void listLooks(Workspace & workspace, LookDone<model::SavedLooks> done)
{
    runOnLooks<model::SavedLooks>(workspace, &model::LookLibrary::list, std::move(done));
}

void useLook(Workspace & workspace, color::ProfileId id, bool is_used, LookDone<void> done)
{
    runOnLooks<void>(workspace, [id = std::move(id), is_used](model::LookLibrary & looks) { return looks.use(id, is_used); },
        std::move(done));
}

void renameLook(Workspace & workspace, color::ProfileId id, std::string label, LookDone<void> done)
{
    runOnLooks<void>(workspace, [id = std::move(id), label = std::move(label)](model::LookLibrary & looks) {
        return looks.rename(id, label);
    }, std::move(done));
}

void deleteLook(Workspace & workspace, color::ProfileId id, LookDone<void> done)
{
    runOnLooks<void>(workspace, [id = std::move(id)](model::LookLibrary & looks) { return looks.remove(id); }, std::move(done));
}

void importLook(Workspace & workspace, fs::path file, LookDone<model::SavedLook> done, std::string mark)
{
    runOnLooks<model::SavedLook>(workspace, [file = std::move(file), mark = std::move(mark)](model::LookLibrary & looks) {
        return looks.importFile(file, mark); },
        std::move(done));
}

void exportLook(Workspace & workspace, color::ProfileId id, fs::path folder, LookDone<fs::path> done)
{
    runOnLooks<fs::path>(workspace, [id = std::move(id), folder = std::move(folder)](model::LookLibrary & looks) {
        return looks.exportFile(id, folder);
    }, std::move(done));
}

fs::path defaultLookFolder()
{
    return applicationDataFolder() / "looks";
}
}
