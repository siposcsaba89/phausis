#include "catalog/imported_files.h"

#include <algorithm>
#include <format>
#include <mutex>
#include <system_error>
#include <utility>
#include <core/file_system.h>
#include "database.h"

namespace fs = std::filesystem;

namespace catalog
{
namespace
{
constexpr int VERSION = 1;

constexpr const char * LAYOUT = R"(
CREATE TABLE IF NOT EXISTS files (id INTEGER PRIMARY KEY, name TEXT NOT NULL, size INTEGER NOT NULL, time INTEGER,
    camera TEXT NOT NULL, hash TEXT NOT NULL, origin INTEGER NOT NULL);
CREATE UNIQUE INDEX IF NOT EXISTS files_once ON files (size, name, ifnull(time, 0));
)";

constexpr size_t MOST_ROWS = 2'000'000;
constexpr size_t LONGEST_TEXT = 1000;
constexpr int LONGEST_VALUE = 1 << 20;

core::ImportedFile readEntry(const Database::Query & query)
{
    core::ImportedFile file{query.text(1), uint64_t(query.number(0)), {}, query.text(3), query.text(4), core::ImportOrigin(query.number(5))};
    if (!query.isNothing(2))
        file.time = std::chrono::local_seconds(std::chrono::seconds(query.number(2)));
    return file;
}

std::vector<std::string> definitionsIn(Database & database)
{
    std::vector<std::string> definitions;
    Database::Query query(database, "SELECT type || ' ' || name || ' ' || ifnull(sql, '') FROM sqlite_schema ORDER BY name");
    while (query.next())
        definitions.push_back(query.text(0));
    return definitions;
}

/// SQLite would run the expressions of a foreign table, index or trigger even while it only checks and reads the file.
bool hasOurLayout(Database & database)
{
    Database ours(":memory:");
    ours.run(LAYOUT);
    return definitionsIn(database) == definitionsIn(ours);
}

bool isUsable(const core::ImportedFile & file)
{
    return !file.name.empty() && int64_t(file.size) >= 0 && file.origin >= core::ImportOrigin::Import && file.origin <= core::ImportOrigin::Marked &&
        std::max({file.name.size(), file.camera.size(), file.hash.size()}) <= LONGEST_TEXT;
}

class DatabaseStore final : public core::ImportedStore
{
public:
    explicit DatabaseStore(fs::path file) : m_file(std::move(file)) {}

    model::Result<std::vector<core::ImportedFile>> find(uint64_t size) override
    {
        return guarded([&] {
            std::vector<core::ImportedFile> result;
            Database::Query query(*m_database, "SELECT size, name, time, camera, hash, origin FROM files WHERE size = ? ORDER BY name");
            query.bind(int64_t(size));
            while (query.next())
                result.push_back(readEntry(query));
            return result;
        });
    }

    model::Result<size_t> count() override
    {
        return guarded([&] { return size_t(m_database->number("SELECT count(*) FROM files")); });
    }

    model::Result<size_t> add(std::span<const core::ImportedFile> files) override
    {
        return change(files, [&](const core::ImportedFile & file) { insert(file, file.origin == core::ImportOrigin::Import); });
    }

    model::Result<size_t> addMissing(std::span<const core::ImportedFile> files)
    {
        return change(files, [&](const core::ImportedFile & file) { insert(file, false); });
    }

    model::Result<void> copyTo(const fs::path & copy)
    {
        return guarded([&] { return Database::Query(*m_database, "VACUUM INTO ?").bind(core::toUtf8(copy)).next(); })
            .transform([](bool) {});
    }

    model::Result<size_t> removeMarked(std::span<const core::ImportedFile> files) override
    {
        return change(files, [&](const core::ImportedFile & file) {
            Database::Query query(*m_database, "DELETE FROM files WHERE size = ? AND name = ? AND time IS ? AND origin = ?");
            bindKey(query, file).bind(int64_t(core::ImportOrigin::Marked)).next();
        });
    }
private:
    void insert(const core::ImportedFile & file, bool replaces)
    {
        Database::Query query(*m_database, replaces ?
            "INSERT OR REPLACE INTO files (size, name, time, camera, hash, origin) VALUES (?, ?, ?, ?, ?, ?)" :
            "INSERT OR IGNORE INTO files (size, name, time, camera, hash, origin) VALUES (?, ?, ?, ?, ?, ?)");
        bindKey(query, file).bind(file.camera).bind(file.hash).bind(int64_t(file.origin)).next();
    }

    static Database::Query & bindKey(Database::Query & query, const core::ImportedFile & file)
    {
        query.bind(int64_t(file.size)).bind(file.name);
        return file.time ? query.bind(int64_t(file.time->time_since_epoch().count())) : query.bindNothing();
    }

    template <typename Function>
    model::Result<size_t> change(std::span<const core::ImportedFile> files, Function change_one)
    {
        return guarded([&] {
            size_t count = 0;
            Transaction transaction(*m_database);
            for (const core::ImportedFile & file : files)
            {
                change_one(file);
                count += size_t(m_database->number("SELECT changes()"));
            }
            transaction.commit();
            return count;
        });
    }

    template <typename Function>
    auto guarded(Function function) -> model::Result<decltype(function())>
    {
        const std::lock_guard lock(m_mutex);
        try
        {
            if (!m_database)
                if (const auto opened = open(); !opened)
                    return std::unexpected(opened.error());
            return function();
        }
        catch (const DatabaseError & error)
        {
            return problem(error.isDamage() ? model::ErrorCode::Corrupt : error.isBusy() ? model::ErrorCode::Busy :
                model::ErrorCode::IoFailure, error.what());
        }
    }

    model::Result<void> open()
    {
        std::error_code ignored;
        fs::create_directories(m_file.parent_path(), ignored);
        auto database = std::make_unique<Database>(m_file);
        database->run("PRAGMA busy_timeout = 2000");
        if (database->number("PRAGMA user_version") > VERSION)
            return problem(model::ErrorCode::Unsupported, "it was written by a newer PixelLight");
        database->run("PRAGMA journal_mode = WAL");
        database->run("PRAGMA synchronous = FULL");
        database->run(LAYOUT);
        database->run(std::format("PRAGMA user_version = {}", VERSION).c_str());
        m_database = std::move(database);
        return {};
    }

    std::unexpected<model::Error> problem(model::ErrorCode code, const std::string & reason) const
    {
        return std::unexpected(model::Error{code,
            std::format("the list of imported photos {} cannot be used: {}", core::toUtf8(m_file), reason)});
    }

    const fs::path m_file;
    std::mutex m_mutex;
    std::unique_ptr<Database> m_database;
};
}

fs::path defaultImportedFile()
{
    return core::applicationDataFolder() / "imported.db";
}

std::shared_ptr<core::ImportedStore> openImportedFiles(fs::path file)
{
    return std::make_shared<DatabaseStore>(std::move(file));
}

model::Result<void> copyImportedFiles(const fs::path & file, const fs::path & copy)
{
    return DatabaseStore(file).copyTo(copy);
}

model::Result<std::vector<core::ImportedFile>> readImportedCopy(const fs::path & copy)
{
    const auto refuse = [](model::ErrorCode code, const std::string & reason) {
        return std::unexpected(model::Error{code, "the list of imported photos in the backup cannot be used: " + reason});
    };
    try
    {
        Database database(copy);
        database.limitLength(LONGEST_VALUE);
        database.run("PRAGMA trusted_schema = OFF");
        if (database.number("PRAGMA user_version") > VERSION)
            return refuse(model::ErrorCode::Unsupported, "it was written by a newer PixelLight");
        if (!hasOurLayout(database))
            return refuse(model::ErrorCode::Corrupt, "it has another layout");
        if (Database::Query check(database, "PRAGMA quick_check(1)"); !check.next() || check.text(0) != "ok")
            return refuse(model::ErrorCode::Corrupt, "it is damaged");
        std::vector<core::ImportedFile> files;
        Database::Query query(database, "SELECT size, name, time, camera, hash, origin FROM files");
        while (query.next())
        {
            files.push_back(readEntry(query));
            if (files.size() > MOST_ROWS || !isUsable(files.back()))
                return refuse(model::ErrorCode::Corrupt, "an entry is not valid");
        }
        return files;
    }
    catch (const DatabaseError & error)
    {
        return refuse(model::ErrorCode::Corrupt, error.what());
    }
}

model::Result<size_t> addMissingImports(const fs::path & file, std::span<const core::ImportedFile> files)
{
    return DatabaseStore(file).addMissing(files);
}
}
