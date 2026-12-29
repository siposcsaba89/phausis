#include <common/backup.h>

#include <algorithm>
#include <format>
#include <map>
#include <utility>
#include <backup_names.h>
#include <catalog/imported_files.h>
#include <edit_format.h>
#include <exceptions.h>
#include <file_names.h>
#include <log/log.h>
#include <model/program_name.h>
#include <rawio/look_merge.h>

namespace fs = std::filesystem;

namespace common
{
namespace
{
constexpr std::string_view JSON_ENDING = ".json";
constexpr int MOST_NAMESAKES = 99;
constexpr size_t HASH_DIGITS = 16;

using Counts = RestoredBackup::Counts;
using Key = fs::path::string_type;

struct Step
{
    fs::path file;
    std::string text;
    size_t * count = nullptr; /// what the step adds to. Without it the file is replaced
};

/// Reads everything that is there and decides what to write. Only run() changes something.
class Restore
{
public:
    Restore(const BackupPlaces & places, const Backup & backup, core::FileSystem & files, RestoredBackup & result) :
        m_places(places), m_backup(backup), m_files(files), m_result(result)
    {
    }

    model::Result<void> plan()
    {
        return planPresets().and_then([&] { return planLooks(); }).and_then([&] { return planEdits(); });
    }

    model::Result<void> run()
    {
        for (const std::string_view folder : {PRESETS, LOOKS, EDITS})
            if (const auto created = m_files.createFolders(m_places.data / folder); !created)
                return created;
        if (!m_backup.imported.empty())
        {
            const auto added = catalog::addMissingImports(m_places.data / IMPORTED, m_backup.imported);
            if (!added)
                return std::unexpected(added.error());
            m_result.imported = {.added = *added, .same = m_backup.imported.size() - *added};
        }
        for (const Step & step : m_steps)
        {
            if (const auto written = step.count ? core::writeNewFile(m_files, step.file, step.text) :
                    core::writeInOneStep(m_files, step.file, step.text); !written)
                return written;
            if (step.count)
                ++*step.count;
        }
        return {};
    }
private:
    model::Result<std::vector<fs::path>> namesIn(const fs::path & folder)
    {
        auto names = m_files.fileNames(folder);
        if (!names && names.error().code == model::ErrorCode::NotFound)
            return std::vector<fs::path>();
        return names;
    }

    model::Result<std::map<Key, std::string>> contentsOf(const fs::path & folder)
    {
        const auto names = namesIn(folder);
        if (!names)
            return std::unexpected(names.error());
        std::map<Key, std::string> contents;
        for (const fs::path & name : *names)
            contents.emplace(core::nameKey(name), name.extension() == JSON_ENDING ? m_files.read(folder / name).value_or("") : "");
        return contents;
    }

    void planFile(const fs::path & folder, std::map<Key, std::string> & contents, const std::string & name, const std::string & text,
        bool is_renamed, Counts & counts)
    {
        for (int number = 1; number <= MOST_NAMESAKES; ++number)
        {
            const auto file = core::checkedName(number == 1 ? name : std::format("{} ({})", name, number), JSON_ENDING);
            if (!file)
                break;
            const auto [found, is_free] = contents.try_emplace(core::nameKey(*file), text);
            if (is_free)
            {
                m_steps.push_back({folder / *file, text, is_renamed || number > 1 ? &counts.renamed : &counts.added});
                return;
            }
            if (found->second == text)
            {
                ++counts.same;
                return;
            }
        }
        ++counts.unusable;
    }

    model::Result<void> planPresets()
    {
        const fs::path folder = m_places.data / PRESETS;
        auto contents = contentsOf(folder);
        if (!contents)
            return std::unexpected(contents.error());
        for (const auto & [name, text] : m_backup.presets)
            if (const auto preset = core::parsePreset(text); !preset && preset.error().code != model::ErrorCode::Unsupported)
                ++m_result.presets.unusable;
            else
                planFile(folder, *contents, core::toUtf8(name.stem()), text, false, m_result.presets);
        return {};
    }

    model::Result<void> planLooks()
    {
        const fs::path folder = m_places.data / LOOKS;
        auto contents = contentsOf(folder);
        if (!contents)
            return std::unexpected(contents.error());
        const Key choices = core::nameKey(LOOK_CHOICES);
        rawio::LookTexts own, backup{.choices = m_backup.look_choices};
        for (const auto & [key, text] : *contents)
            if (key == choices)
                own.choices = text;
            else
                own.looks.push_back(text);
        for (const Backup::File & file : m_backup.looks)
            backup.looks.push_back(file.text);

        rawio::LookMerge merge = rawio::planLookMerge(own, backup);
        m_result.looks = {.same = merge.same, .unusable = merge.unusable};
        for (const rawio::LookMerge::NewLook & look : merge.looks)
            planFile(folder, *contents, look.file_name, look.text, look.is_renamed, m_result.looks);
        if (merge.choices)
            m_steps.push_back({folder / LOOK_CHOICES, std::move(*merge.choices)});
        return {};
    }

    /// The name of the photo with the hash of its path. A second hash is there when several photos had this path.
    static Key photoPlaceOf(const fs::path & name)
    {
        std::string text = core::toUtf8(name);
        text.resize(text.size() - model::EDIT_ENDING.size());
        const size_t last = text.rfind('.');
        const size_t dash = text.find('-', last == text.npos ? 0 : last);
        if (last != text.npos && dash == last + 1 + HASH_DIGITS)
            text.resize(last);
        return core::nameKey(std::u8string(text.begin(), text.end()));
    }

    /// Two files can be for the same photo under different names, and then a new one could hide the one that is there.
    bool canBeOfSamePhoto(const core::ParsedEdit & added, const fs::path & own_file)
    {
        const auto own = m_files.read(own_file).and_then([](const std::string & text) { return core::parseEdit(text); });
        return !own || !own->fingerprint || !added.fingerprint || (own->fingerprint->size == added.fingerprint->size &&
            own->fingerprint->start_hash == added.fingerprint->start_hash);
    }

    model::Result<void> planEdits()
    {
        const fs::path folder = m_places.data / EDITS;
        const auto names = namesIn(folder);
        if (!names)
            return std::unexpected(names.error());
        std::map<Key, fs::path> own;
        std::multimap<Key, fs::path> own_places;
        for (const fs::path & name : *names)
            if (core::toUtf8(name).ends_with(model::EDIT_ENDING))
            {
                own.emplace(core::nameKey(name), name);
                own_places.emplace(photoPlaceOf(name), name);
            }
        for (const auto & [name, text] : m_backup.edits)
        {
            const auto edit = core::parseEdit(text);
            const auto same_name = own.find(core::nameKey(name));
            const auto [first, last] = own_places.equal_range(photoPlaceOf(name));
            if (!edit)
                ++m_result.edits.unusable;
            else if (same_name != own.end() && m_files.read(folder / same_name->second) == text)
                ++m_result.edits.same;
            else if (same_name != own.end() || std::any_of(first, last, [&](const auto & place) {
                    return canBeOfSamePhoto(*edit, folder / place.second); }))
                ++m_result.edits.kept;
            else
            {
                own.emplace(core::nameKey(name), name);
                m_steps.push_back({folder / name, text, &m_result.edits.added});
            }
        }
        return {};
    }

    const BackupPlaces & m_places;
    const Backup & m_backup;
    core::FileSystem & m_files;
    RestoredBackup & m_result;
    std::vector<Step> m_steps;
};

/// Not on the network: only asking for such a folder would sign in to a computer that the backup names.
bool isFolderHere(const fs::path & folder, core::FileSystem & files)
{
    return folder.is_absolute() && !folder.generic_u8string().starts_with(u8"//") && files.isFolder(folder);
}

std::vector<fs::path> joined(std::vector<fs::path> folders, const std::vector<fs::path> & more)
{
    for (const fs::path & folder : more)
        if (!std::ranges::contains(folders, folder))
            folders.push_back(folder);
    return folders;
}
}

RestoredBackup restoreBackup(const BackupPlaces & places, const Backup & backup, core::FileSystem & files)
{
    RestoredBackup result;
    const auto restored = core::withoutExceptions([&] {
        Restore restore(places, backup, files, result);
        return restore.plan().and_then([&] { return restore.run(); });
    });
    if (!restored)
    {
        result.problem = restored.error();
        logging::error("The backup was not restored completely: {}", restored.error().message);
    }
    return result;
}

Settings withoutMissingFolders(Settings settings, core::FileSystem & files)
{
    const auto is_missing = [&](const fs::path & folder) { return !isFolderHere(folder, files); };
    std::erase_if(settings.gallery.favourites, is_missing);
    std::erase_if(settings.gallery.recent, is_missing);
    for (auto * folder : {&settings.exporting.folder, &settings.importing.folder})
        if (*folder && is_missing(**folder))
            folder->reset();
    return settings;
}

Settings restoredSettings(const Settings & now, Settings backup)
{
    backup.mcp_folders = now.mcp_folders;
    backup.updates = now.updates;
    backup.graphics_chip = now.graphics_chip;
    backup.screen_colours = now.screen_colours;
    backup.layout = now.layout;
    backup.gallery.last_folder = now.gallery.last_folder;
    backup.gallery.favourites = joined(now.gallery.favourites, backup.gallery.favourites);
    backup.gallery.recent = joined(now.gallery.recent, backup.gallery.recent);
    if (!backup.exporting.folder)
        backup.exporting.folder = now.exporting.folder;
    backup.exporting.beside_photos |= !backup.exporting.folder;
    if (!backup.importing.folder)
        backup.importing.folder = now.importing.folder;
    return backup;
}

Settings restoredAgain(Settings now, const Settings & before, const Settings & backup)
{
    const Settings restored = restoredSettings(now, backup);
    const auto take = [&](auto section) {
        if (now.*section == before.*section)
            now.*section = restored.*section;
    };
    GallerySettings before_moving = before.gallery;
    before_moving.last_folder = now.gallery.last_folder;
    before_moving.recent = now.gallery.recent;
    if (now.gallery == before_moving)
        now.gallery = restored.gallery;
    take(&Settings::editor);
    take(&Settings::exporting);
    take(&Settings::renaming);
    take(&Settings::importing);
    return now;
}
}
