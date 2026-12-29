#include <common/backup.h>

#include <algorithm>
#include <chrono>
#include <format>
#include <set>
#include <utility>
#include <backup_names.h>
#include <catalog/imported_files.h>
#include <common/version.h>
#include <core/file_saver.h>
#include <core/local_time.h>
#include <exceptions.h>
#include <file_names.h>
#include <log/log.h>
#include <model/program_name.h>
#include <nlohmann/json.hpp>
#include <zip_file.h>
#include <zip_reader.h>

namespace fs = std::filesystem;

namespace common
{
namespace
{
constexpr int FORMAT_VERSION = 1;
constexpr size_t MOST_ENTRIES = 60000;
constexpr uint64_t LARGEST_LOOK = 1 << 20, LARGEST_EDIT = 16 << 20, LARGEST_LIST = 256 << 20, LARGEST_TOTAL = 512 << 20;
constexpr uint64_t LARGEST_ZIP = LARGEST_TOTAL + (64 << 20);
constexpr int DEEPEST_JSON = 64;
constexpr size_t LONGEST_VERSION = 60;
constexpr std::string_view JSON_ENDING = ".json", DAMAGED_CHOICES = "choices damaged";

struct Kind
{
    std::string_view folder;
    std::string_view ending;
    uint64_t largest;
    std::vector<Backup::File> Backup::* files;
};

constexpr Kind KINDS[] = {{EDITS, model::EDIT_ENDING, LARGEST_EDIT, &Backup::edits}, {PRESETS, JSON_ENDING, LARGEST_LOOK, &Backup::presets},
    {LOOKS, JSON_ENDING, LARGEST_LOOK, &Backup::looks}};

std::unexpected<model::Error> refuse(const std::string & reason, model::ErrorCode code = model::ErrorCode::Corrupt)
{
    return std::unexpected(model::Error{code, "the backup cannot be used: " + reason});
}

class TemporaryList
{
public:
    TemporaryList(core::FileSystem & files, const fs::path & data) : m_files(files), m_path(data / "imported.db.backup.tmp") { clear(); }
    ~TemporaryList() { clear(); }
    TemporaryList(const TemporaryList &) = delete;
    TemporaryList & operator=(const TemporaryList &) = delete;

    const fs::path & path() const { return m_path; }
private:
    void clear()
    {
        for (const char * ending : {"", "-wal", "-shm", "-journal"})
            if (fs::path file = fs::path(m_path) += ending; m_files.exists(file))
                static_cast<void>(m_files.remove(file));
    }

    core::FileSystem & m_files;
    fs::path m_path;
};

std::optional<fs::path> usableName(const std::string & name, std::string_view ending)
{
    if (!name.ends_with(ending) || name.size() == ending.size())
        return std::nullopt;
    const auto checked = core::checkedName(name.substr(0, name.size() - ending.size()), ending);
    return checked ? std::optional(*checked) : std::nullopt;
}

/// Deeper ones could use up the stack when they are read or written later.
bool isTooDeep(std::string_view json)
{
    int depth = 0;
    bool is_text = false;
    for (size_t i = 0; i < json.size(); ++i)
        if (is_text)
        {
            if (json[i] == '\\')
                ++i;
            else if (json[i] == '"')
                is_text = false;
        }
        else if (json[i] == '"')
            is_text = true;
        else if (json[i] == '{' || json[i] == '[')
        {
            if (++depth > DEEPEST_JSON)
                return true;
        }
        else if (json[i] == '}' || json[i] == ']')
            --depth;
    return false;
}

class Writer
{
public:
    Writer(const BackupPlaces & places, core::FileSystem & files, ZipFile & zip) : m_places(places), m_files(files), m_zip(zip) {}

    void addManifest(const std::string & date)
    {
        add(std::string(MANIFEST), nlohmann::ordered_json{{"format_version", FORMAT_VERSION}, {"program", model::PROGRAM_NAME},
            {"version", version()}, {"date", date}}.dump(2) + "\n");
    }

    model::Result<void> addFolder(const Kind & kind)
    {
        const fs::path folder = m_places.data / kind.folder;
        const auto names = m_files.fileNames(folder);
        if (!names && names.error().code != model::ErrorCode::NotFound)
            return std::unexpected(names.error());
        for (const fs::path & name : names.value_or(std::vector<fs::path>()))
        {
            const std::string text = core::toUtf8(name);
            if (!text.ends_with(kind.ending) || (kind.folder == LOOKS && text.starts_with(DAMAGED_CHOICES)))
                continue;
            const auto content = usableName(text, kind.ending) ? readJson(folder / name, kind.largest) :
                model::Result<std::string>(refuse("the name is not allowed on every system"));
            if (content)
                add(std::format("{}/{}", kind.folder, text), *content);
            else
                leaveOut(folder / name, content.error());
        }
        return {};
    }

    void addImported()
    {
        const fs::path file = m_places.data / IMPORTED;
        if (!m_files.exists(file))
            return;
        const TemporaryList copy(m_files, m_places.data);
        const auto content = catalog::copyImportedFiles(file, copy.path())
            .and_then([&] { return catalog::readImportedCopy(copy.path()); })
            .and_then([&](const std::vector<core::ImportedFile> &) { return readFile(copy.path(), LARGEST_LIST); });
        if (content)
            add(std::string(IMPORTED), *content);
        else
            leaveOut(file, content.error());
    }

    void addSettings()
    {
        if (!m_files.exists(m_places.settings_file))
            return;
        const auto content = readJson(m_places.settings_file, LARGEST_LOOK);
        if (content && parseSettings(*content))
            add(std::string(SETTINGS), *content);
        else
            leaveOut(m_places.settings_file, content ? model::Error{model::ErrorCode::Corrupt, "damaged"} : content.error());
    }

    bool isTooLarge() const { return m_entries > MOST_ENTRIES || m_size > LARGEST_TOTAL; }
    size_t entries() const { return m_entries; }
    size_t leftOut() const { return m_left_out; }
private:
    model::Result<std::string> readFile(const fs::path & file, uint64_t largest)
    {
        return m_files.size(file).and_then([&](uint64_t size) {
            return size > largest ? model::Result<std::string>(refuse("the file is too large")) : m_files.read(file);
        });
    }
    model::Result<std::string> readJson(const fs::path & file, uint64_t largest)
    {
        return readFile(file, largest).and_then([](std::string && text) -> model::Result<std::string> {
            if (isTooDeep(text))
                return refuse("the file is nested too deeply");
            return std::move(text);
        });
    }
    void add(const std::string & name, std::string_view content)
    {
        ++m_entries;
        m_size += content.size();
        if (!isTooLarge())
            m_zip.add(name, content);
    }
    void leaveOut(const fs::path & file, const model::Error & error)
    {
        logging::warning("Not in the backup: {}: {}", logging::quoted(file), error.message);
        ++m_left_out;
    }

    const BackupPlaces & m_places;
    core::FileSystem & m_files;
    ZipFile & m_zip;
    size_t m_entries = 0;
    uint64_t m_size = 0;
    size_t m_left_out = 0;
};

fs::path freeFile(core::FileSystem & files, const fs::path & folder, const std::string & date)
{
    fs::path file = folder / std::format("{}-backup-{}.zip", model::PROGRAM_NAME, date);
    for (int number = 2; files.exists(file); ++number)
        file = folder / std::format("{}-backup-{} ({}).zip", model::PROGRAM_NAME, date, number);
    return file;
}

class Reader
{
public:
    Reader(const BackupPlaces & places, core::FileSystem & files, std::string_view zip) : m_places(places), m_files(files), m_zip(zip) {}

    model::Result<Backup> read()
    {
        const auto entries = listZip(m_zip, MOST_ENTRIES);
        if (!entries)
            return std::unexpected(entries.error());
        const auto manifest = std::ranges::find(*entries, MANIFEST, &ZipEntry::name);
        if (manifest == entries->end() || manifest->size > LARGEST_LOOK)
            return refuse("it was not made by Phausis");
        return unpackText(*manifest).and_then([&](const std::string & text) { return readManifest(text); })
            .and_then([&] { return place(*entries); })
            .and_then([&] { return readAll(); })
            .transform([&] { return std::move(m_backup); });
    }
private:
    struct Place
    {
        const ZipEntry * entry;
        const Kind * kind = nullptr;
        fs::path name = {};
    };

    model::Result<std::string> unpackText(const ZipEntry & entry) const
    {
        return unpack(m_zip, entry).and_then([](std::string && text) -> model::Result<std::string> {
            if (isTooDeep(text))
                return refuse("a file is nested too deeply");
            return std::move(text);
        });
    }

    model::Result<void> readManifest(const std::string & text)
    {
        const auto manifest = nlohmann::json::parse(text, nullptr, false);
        if (!manifest.is_object() || !manifest.contains("format_version") || !manifest["format_version"].is_number_integer() ||
            manifest["format_version"] < 1)
            return refuse("it was not made by Phausis");
        if (manifest["format_version"] > FORMAT_VERSION)
            return refuse("a newer Phausis has made it", model::ErrorCode::Unsupported);
        const auto plain = [&](const char * name) {
            const std::string value = manifest.contains(name) && manifest[name].is_string() ? manifest[name].get<std::string>() : "";
            const bool is_plain = value.size() <= LONGEST_VERSION && std::ranges::all_of(value, [](unsigned char c) {
                return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '.' || c == '-' || c == '+'; });
            return is_plain ? value : std::string();
        };
        m_backup.version = plain("version");
        m_backup.date = plain("date");
        return {};
    }

    /// Checks all names and sizes before anything else is unpacked.
    model::Result<void> place(const std::vector<ZipEntry> & entries)
    {
        std::set<std::string_view> names;
        uint64_t total = 0;
        for (const ZipEntry & entry : entries)
        {
            if (!names.insert(entry.name).second)
                return refuse("a name is there twice");
            const auto found = placeOf(entry);
            if (!found)
                return std::unexpected(found.error());
            total += entry.size;
            const uint64_t largest = found->kind ? found->kind->largest : entry.name == IMPORTED ? LARGEST_LIST : LARGEST_LOOK;
            if (entry.size > largest || total > LARGEST_TOTAL)
                return refuse("it is too large");
            if (entry.name != MANIFEST && !entry.name.ends_with('/'))
                m_places_of_entries.push_back(*found);
        }
        return {};
    }

    static model::Result<Place> placeOf(const ZipEntry & entry)
    {
        if (entry.name == MANIFEST || entry.name == IMPORTED || entry.name == SETTINGS)
            return Place{&entry};
        for (const Kind & kind : KINDS)
        {
            const std::string start = std::string(kind.folder) + "/";
            if (!entry.name.starts_with(start))
                continue;
            if (entry.name == start && entry.size == 0)
                return Place{&entry};
            if (const auto name = usableName(entry.name.substr(start.size()), kind.ending))
                return Place{&entry, &kind, *name};
        }
        return refuse("it has a file with a name that is not allowed");
    }

    model::Result<void> readAll()
    {
        for (const Place & place : m_places_of_entries)
        {
            const auto read = place.entry->name == IMPORTED ? readImported(*place.entry) :
                unpackText(*place.entry).transform([&](std::string && text) { take(place, std::move(text)); });
            if (!read)
                return read;
        }
        return {};
    }

    model::Result<void> readImported(const ZipEntry & entry)
    {
        const TemporaryList copy(m_files, m_places.data);
        return m_files.createFolders(m_places.data)
            .and_then([&] { return unpack(m_zip, entry); })
            .and_then([&](const std::string & content) { return m_files.write(copy.path(), content); })
            .and_then([&] { return catalog::readImportedCopy(copy.path()); })
            .transform([&](std::vector<core::ImportedFile> && imported) { m_backup.imported = std::move(imported); });
    }

    void take(const Place & place, std::string text)
    {
        if (!place.kind)
        {
            if (auto settings = parseSettings(text))
                m_backup.settings = std::move(*settings);
        }
        else if (place.kind->folder == LOOKS && place.name == LOOK_CHOICES)
            m_backup.look_choices = std::move(text);
        else
            (m_backup.*place.kind->files).push_back({place.name, std::move(text)});
    }

    const BackupPlaces & m_places;
    core::FileSystem & m_files;
    const std::string_view m_zip;
    std::vector<Place> m_places_of_entries;
    Backup m_backup;
};

size_t entriesOf(const Backup & backup, bool has_list)
{
    return 1 + backup.edits.size() + backup.presets.size() + backup.looks.size() + backup.look_choices.has_value() +
        backup.settings.has_value() + has_list;
}
}

model::Result<WrittenBackup> writeBackup(const BackupPlaces & places, const fs::path & folder, const std::shared_ptr<core::FileSystem> & files)
{
    return core::withoutExceptions([&]() -> model::Result<WrittenBackup> {
        const std::string date = std::format("{:%Y-%m-%d}", core::localNow());
        WrittenBackup result{.file = freeFile(*files, folder, date)};
        ZipFile zip(core::saver(files), result.file);
        Writer writer(places, *files, zip);
        writer.addManifest(date);
        for (const Kind & kind : KINDS)
            if (const auto added = writer.addFolder(kind); !added)
                return std::unexpected(added.error());
        writer.addSettings();
        const size_t before = writer.entries();
        writer.addImported();
        const bool has_list = writer.entries() > before;
        if (writer.isTooLarge())
            return std::unexpected(model::Error{model::ErrorCode::OutOfMemory, "there is too much for one backup"});
        if (const auto written = zip.finish(); !written)
            return std::unexpected(written.error());

        auto content = readBackup(places, result.file, *files);
        if (content && entriesOf(*content, has_list) != writer.entries())
            content = refuse("it is not complete");
        if (!content)
        {
            static_cast<void>(files->remove(result.file));
            return std::unexpected(content.error());
        }
        result.content = std::move(*content);
        result.left_out = writer.leftOut();
        return result;
    });
}

model::Result<Backup> readBackup(const BackupPlaces & places, const fs::path & file, core::FileSystem & files)
{
    return core::withoutExceptions([&]() -> model::Result<Backup> {
        const auto size = files.size(file);
        if (!size)
            return std::unexpected(size.error());
        if (*size > LARGEST_ZIP)
            return refuse("it is too large");
        return files.read(file, size_t(*size)).and_then([&](const std::string & zip) { return Reader(places, files, zip).read(); });
    });
}
}
