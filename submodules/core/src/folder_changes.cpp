#include "core/folder_changes.h"

#include <algorithm>
#include <memory>
#include <utility>
#include "exceptions.h"
#include "file_names.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
using Work = std::function<model::Result<void>(FileSystem &)>;

void runOnDisk(Workspace & workspace, Work work, std::function<void(model::Result<void>)> done)
{
    workspace.submit({}, [&workspace, work = std::move(work)](Command & command) {
        const std::shared_ptr<FileSystem> disk = workspace.services().disk;
        if (!disk)
            return command.finish(std::unexpected(model::Error{model::ErrorCode::Unsupported,
                "this program cannot read or change folders"}));
        workspace.services().workers->run(WorkKind::Save, [disk, work, resume = command.continueWith<model::Result<void>>(
            [](Command & command, model::Result<void> result) {
                command.finish(result.transform([] { return CommandResult{true}; }));
            })] { resume(withoutExceptions([&] { return work(*disk); })); });
    }, [done = std::move(done)](const model::Result<CommandResult> & result) {
        if (done)
            done(result.transform([](const CommandResult &) {}));
    });
}
}

void listFolders(Workspace & workspace, fs::path folder, std::function<void(model::Result<std::vector<fs::path>>)> done)
{
    const auto folders = std::make_shared<std::vector<fs::path>>();
    runOnDisk(workspace, [folder = std::move(folder), folders](FileSystem & disk) {
        return disk.folderNames(folder).transform([&](std::vector<fs::path> && names) {
            std::ranges::sort(names);
            for (const fs::path & name : names)
                folders->push_back(folder / name);
        });
    }, [folders, done = std::move(done)](const model::Result<void> & result) {
        if (done)
            done(result.transform([&] { return std::move(*folders); }));
    });
}

void createFolder(Workspace & workspace, fs::path parent, std::string name,
    std::function<void(model::Result<fs::path>)> done)
{
    const auto checked = checkedName(name);
    const fs::path folder = checked ? parent / *checked : fs::path();
    runOnDisk(workspace, [folder, checked = checked.transform([](const fs::path &) {})](FileSystem & disk) {
        return checked ? disk.createFolder(folder) : checked;
    }, [folder, done = std::move(done)](const model::Result<void> & result) {
        if (done)
            done(result.transform([&] { return folder; }));
    });
}

void deleteEmptyFolder(Workspace & workspace, fs::path folder, std::function<void(model::Result<void>)> done)
{
    runOnDisk(workspace, [folder = std::move(folder)](FileSystem & disk) { return disk.removeEmptyFolder(folder); },
        std::move(done));
}
}
