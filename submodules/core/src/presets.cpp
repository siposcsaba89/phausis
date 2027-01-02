#include "core/presets.h"

#include <algorithm>
#include <utility>
#include "core/param_list.h"
#include "core/photo_changes.h"
#include "edit_format.h"
#include "exceptions.h"
#include "file_names.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
constexpr std::string_view ENDING = ".json";
constexpr size_t LARGEST_FILE = 1 << 20;

std::string nameOf(const fs::path & file_name)
{
    return toUtf8(file_name.stem());
}

using Work = std::function<model::Result<void>(PresetFiles &)>;

/// The photo, if there is one, is loaded and waits for it.
void runOnPresets(Workspace & workspace, std::vector<model::PhotoId> photos, std::function<Work(Command &)> prepare,
    std::function<void(Command &)> finish, CommandDone done)
{
    workspace.submit(std::move(photos), [&workspace, prepare = std::move(prepare), finish = std::move(finish)](Command & command) {
        const std::shared_ptr<PresetFiles> presets = workspace.services().presets;
        if (!presets)
            return command.finish(std::unexpected(model::Error{model::ErrorCode::Unsupported, "this program has no presets"}));
        const auto resume = command.continueWith<model::Result<void>>([finish](Command & command, model::Result<void> result) {
            if (!result)
                command.finish(std::unexpected(result.error()));
            else if (finish)
                finish(command);
            else
                command.finish(CommandResult{true});
        });
        workspace.services().workers->run(WorkKind::Save, [presets, work = prepare(command), resume] {
            resume(withoutExceptions([&] { return work(*presets); }));
        });
    }, std::move(done));
}

CommandDone withoutResult(std::function<void(model::Result<void>)> done)
{
    return [done = std::move(done)](const model::Result<CommandResult> & result) {
        if (done)
            done(result.transform([](const CommandResult &) {}));
    };
}

template <typename T>
void readPresets(Workspace & workspace, std::function<model::Result<T>(PresetFiles &)> read, std::function<void(model::Result<T>)> done)
{
    const auto value = std::make_shared<T>();
    runOnPresets(workspace, {}, [read = std::move(read), value](Command &) {
        return [read, value](PresetFiles & presets) {
            return read(presets).transform([&](T && result) { *value = std::move(result); });
        };
    }, nullptr, [value, done = std::move(done)](const model::Result<CommandResult> & result) {
        if (done)
            done(result.transform([&](const CommandResult &) { return std::move(*value); }));
    });
}
}

PresetFiles::PresetFiles(std::shared_ptr<FileSystem> files, fs::path folder) :
    m_files(std::move(files)), m_folder(std::move(folder))
{
}

model::Result<std::vector<fs::path>> PresetFiles::names()
{
    auto names = m_files->fileNames(m_folder);
    if (!names && names.error().code == model::ErrorCode::NotFound)
        return std::vector<fs::path>();
    if (names)
    {
        std::erase_if(*names, [](const fs::path & name) { return name.extension() != ENDING; });
        std::ranges::sort(*names, {}, nameKey);
    }
    return names;
}

model::Result<std::optional<fs::path>> PresetFiles::find(const fs::path & file_name)
{
    return names().transform([&](const std::vector<fs::path> & all) {
        const auto it = std::ranges::find(all, nameKey(file_name), nameKey);
        return it == all.end() ? std::nullopt : std::optional(*it);
    });
}

model::Result<fs::path> PresetFiles::existing(const std::string & name)
{
    return checkedName(name, ENDING).and_then([&](const fs::path & file_name) { return find(file_name); })
        .and_then([](const std::optional<fs::path> & found) -> model::Result<fs::path> {
            if (!found)
                return std::unexpected(model::Error{model::ErrorCode::NotFound, "there is no preset with this name"});
            return *found;
        });
}

model::Result<CopiedSettings> PresetFiles::readFile(const fs::path & file_name)
{
    return m_files->read(m_folder / file_name, LARGEST_FILE).and_then(parsePreset).transform([&](CopiedSettings && settings) {
        settings.preset = nameOf(file_name);
        return std::move(settings);
    });
}

model::Result<PresetList> PresetFiles::list()
{
    const std::lock_guard lock(m_mutex);
    return names().transform([&](const std::vector<fs::path> & all) {
        PresetList result;
        for (const fs::path & file_name : all)
        {
            if (auto preset = readFile(file_name))
                result.presets.push_back(std::move(*preset));
            else
                result.unreadable.push_back({nameOf(file_name), preset.error()});
        }
        return result;
    });
}

model::Result<CopiedSettings> PresetFiles::read(const std::string & name)
{
    const std::lock_guard lock(m_mutex);
    return existing(name).and_then([&](const fs::path & file_name) { return readFile(file_name); });
}

model::Result<void> PresetFiles::save(const std::string & name, const CopiedSettings & settings, bool replace)
{
    const std::lock_guard lock(m_mutex);
    if (settings.settings.empty())
        return std::unexpected(model::Error{model::ErrorCode::InvalidValue, "a preset needs at least one setting"});
    if (settings.settings.contains(model::ParamId::spots))
        return std::unexpected(model::Error{model::ErrorCode::InvalidValue, "a preset cannot have spots, because they belong to one photo"});
    if (settings.settings.contains(model::ParamId::local_adjustments))
        return std::unexpected(model::Error{model::ErrorCode::InvalidValue, "a preset cannot have gradients, because they belong to one photo"});
    const auto file_name = checkedName(name, ENDING);
    if (!file_name)
        return std::unexpected(file_name.error());
    if (const auto made = m_files->createFolders(m_folder); !made)
        return made;
    const auto found = find(*file_name);
    if (!found)
        return std::unexpected(found.error());
    if (*found && !replace)
        return std::unexpected(model::Error{model::ErrorCode::AlreadyExists, "there is a preset with this name already"});
    const std::string text = toText(settings);
    return *found ? writeInOneStep(*m_files, m_folder / **found, text) : writeNewFile(*m_files, m_folder / *file_name, text);
}

model::Result<void> PresetFiles::rename(const std::string & name, const std::string & new_name)
{
    const std::lock_guard lock(m_mutex);
    const auto file_name = existing(name);
    if (!file_name)
        return std::unexpected(file_name.error());
    const auto new_file_name = checkedName(new_name, ENDING);
    if (!new_file_name)
        return std::unexpected(new_file_name.error());
    if (*new_file_name == *file_name)
        return {};
    const auto found = find(*new_file_name);
    if (!found)
        return std::unexpected(found.error());
    if (*found && **found != *file_name)
        return std::unexpected(model::Error{model::ErrorCode::AlreadyExists, "there is a preset with this name already"});
    return m_files->rename(m_folder / *file_name, m_folder / *new_file_name);
}

model::Result<void> PresetFiles::remove(const std::string & name)
{
    const std::lock_guard lock(m_mutex);
    return existing(name).and_then([&](const fs::path & file_name) { return m_files->remove(m_folder / file_name); });
}

fs::path defaultPresetFolder()
{
    return applicationDataFolder() / "presets";
}

std::set<model::ParamId> usualPresetSettings()
{
    using enum model::ParamId;
    std::set<model::ParamId> settings;
    for (const ParamInfo & info : paramList())
        settings.insert(info.id);
    for (const model::ParamId id : {spots, local_adjustments, crop, angle, turn, white_balance_mode, temperature, tint})
        settings.erase(id);
    return settings;
}

void listPresets(Workspace & workspace, std::function<void(model::Result<PresetList>)> done)
{
    readPresets<PresetList>(workspace, &PresetFiles::list, std::move(done));
}

void readPreset(Workspace & workspace, std::string name, std::function<void(model::Result<CopiedSettings>)> done)
{
    readPresets<CopiedSettings>(workspace, [name = std::move(name)](PresetFiles & presets) { return presets.read(name); },
        std::move(done));
}

void savePreset(Workspace & workspace, model::PhotoId photo, std::string name, std::set<model::ParamId> settings, bool replace,
    std::function<void(model::Result<void>)> done)
{
    runOnPresets(workspace, {std::move(photo)}, [=](Command & command) {
        return [name, replace, taken = takeSettings(command.document(), settings)](PresetFiles & presets) {
            return taken.and_then([&](const CopiedSettings & copied) { return presets.save(name, copied, replace); });
        };
    }, nullptr, withoutResult(std::move(done)));
}

void renamePreset(Workspace & workspace, std::string name, std::string new_name, std::function<void(model::Result<void>)> done)
{
    runOnPresets(workspace, {}, [=](Command &) {
        return [name, new_name](PresetFiles & presets) { return presets.rename(name, new_name); };
    }, nullptr, withoutResult(std::move(done)));
}

void deletePreset(Workspace & workspace, std::string name, std::function<void(model::Result<void>)> done)
{
    runOnPresets(workspace, {}, [=](Command &) {
        return [name](PresetFiles & presets) { return presets.remove(name); };
    }, nullptr, withoutResult(std::move(done)));
}

void applyPreset(Workspace & workspace, model::PhotoId photo, std::string name, Origin origin, CommandDone done)
{
    const auto settings = std::make_shared<CopiedSettings>();
    runOnPresets(workspace, {std::move(photo)}, [name = std::move(name), settings](Command &) {
        return [name, settings](PresetFiles & presets) {
            return presets.read(name).transform([&](CopiedSettings && read) { *settings = std::move(read); });
        };
    }, [settings, origin, &workspace](Command & command) { pasteSettings(workspace, command, command.document(), *settings, origin); }, std::move(done));
}

void startPreset(Workspace & workspace, std::string name, std::vector<model::PhotoId> photos, Actor actor,
    std::function<void(model::Result<uint64_t>)> done)
{
    readPreset(workspace, std::move(name), [&workspace, photos = std::move(photos), actor, done = std::move(done)](
        const model::Result<CopiedSettings> & preset) {
        const auto job = preset.transform([&](const CopiedSettings & settings) {
            return startChange(workspace, photos, actor,
                [settings](Workspace & workspace, model::PhotoId photo, Origin origin, CommandDone done) {
                    pasteSettings(workspace, std::move(photo), settings, origin, std::move(done));
                });
        });
        if (done)
            done(job);
    });
}
}
