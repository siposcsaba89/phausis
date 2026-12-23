#include "catalog/imported_files.h"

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

class DatabaseStore final : public core::ImportedStore
{
public:
    explicit DatabaseStore(fs::path file) : m_file(std::move(file)) {}

    model::Result<std::vector<core::ImportedFile>> find(uint64_t size) override
    {
        return guarded([&] {
            std::vector<core::ImportedFile> result;
            Database::Query query(*m_database, "SELECT name, time, camera, hash, origin FROM files WHERE size = ? ORDER BY name");
            query.bind(int64_t(size));
            while (query.next())
            {
                core::ImportedFile file{query.text(0), size, {}, query.text(2), query.text(3), core::ImportOrigin(query.number(4))};
                if (!query.isNothing(1))
                    file.time = std::chrono::local_seconds(std::chrono::seconds(query.number(1)));
                result.push_back(std::move(file));
            }
            return result;
        });
    }

    model::Result<size_t> count() override
    {
        return guarded([&] { return size_t(m_database->number("SELECT count(*) FROM files")); });
    }

    model::Result<size_t> add(std::span<const core::ImportedFile> files) override
    {
        return change(files, [&](const core::ImportedFile & file) {
            Database::Query query(*m_database, file.origin == core::ImportOrigin::Import ?
                "INSERT OR REPLACE INTO files (size, name, time, camera, hash, origin) VALUES (?, ?, ?, ?, ?, ?)" :
                "INSERT OR IGNORE INTO files (size, name, time, camera, hash, origin) VALUES (?, ?, ?, ?, ?, ?)");
            bindKey(query, file).bind(file.camera).bind(file.hash).bind(int64_t(file.origin)).next();
        });
    }

    model::Result<size_t> removeMarked(std::span<const core::ImportedFile> files) override
    {
        return change(files, [&](const core::ImportedFile & file) {
            Database::Query query(*m_database, "DELETE FROM files WHERE size = ? AND name = ? AND time IS ? AND origin = ?");
            bindKey(query, file).bind(int64_t(core::ImportOrigin::Marked)).next();
        });
    }
private:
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
}
