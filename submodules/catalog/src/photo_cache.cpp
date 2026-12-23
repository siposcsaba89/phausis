#include "catalog/photo_cache.h"

#include <cstdlib>
#include <format>
#include <map>
#include <mutex>
#include <system_error>
#include <utility>
#include "database.h"

namespace fs = std::filesystem;

namespace catalog
{
namespace
{
/// Raised when the layout or the content of the thumbnails changes.
constexpr int VERSION = 1;
constexpr size_t MAX_WAITING_USES = 200;
constexpr int MAX_BUSY = 3;

constexpr const char * LAYOUT = R"(
CREATE TABLE IF NOT EXISTS thumbnails (id INTEGER PRIMARY KEY, key TEXT NOT NULL UNIQUE, bytes INTEGER NOT NULL,
    used INTEGER NOT NULL, jpeg BLOB NOT NULL);
CREATE INDEX IF NOT EXISTS thumbnails_by_use ON thumbnails (used, bytes);
CREATE TABLE IF NOT EXISTS facts (id INTEGER PRIMARY KEY, key TEXT NOT NULL UNIQUE, capture_time INTEGER);
)";

class Transaction
{
public:
    explicit Transaction(Database & database) : m_database(database)
    {
        m_database.run("BEGIN IMMEDIATE");
    }
    ~Transaction()
    {
        if (!m_committed)
            try
            {
                m_database.run("ROLLBACK");
            }
            catch (const DatabaseError &)
            {
            }
    }
    Transaction(const Transaction &) = delete;
    Transaction & operator=(const Transaction &) = delete;

    void commit()
    {
        m_database.run("COMMIT");
        m_committed = true;
    }
private:
    Database & m_database;
    bool m_committed = false;
};

class DatabaseCache final : public PhotoCache
{
public:
    DatabaseCache(fs::path file, PhotoCacheOptions options) :
        m_file(std::move(file)), m_options(std::move(options))
    {
    }

    ~DatabaseCache() override
    {
        if (m_database)
            guarded([this] {
                writeUses();
                return true;
            });
    }

    std::optional<std::vector<std::byte>> findThumbnail(const std::string & key) override
    {
        return guarded([&]() -> std::optional<std::vector<std::byte>> {
            Database::Query query(*m_database, "SELECT id, jpeg FROM thumbnails WHERE key = ?");
            if (!query.bind(key).next())
                return std::nullopt;
            m_uses[query.number(0)] = ++m_clock;
            return query.bytes(1);
        });
    }

    void storeThumbnail(const std::string & key, std::span<const std::byte> jpeg) override
    {
        guarded([&] {
            Transaction transaction(*m_database);
            Database::Query(*m_database, "INSERT OR REPLACE INTO thumbnails (key, bytes, used, jpeg) VALUES (?, ?, ?, ?)")
                .bind(key).bind(int64_t(jpeg.size())).bind(++m_clock).bind(jpeg).next();
            m_bytes += jpeg.size();
            if (m_uses.size() >= MAX_WAITING_USES || m_bytes > m_options.max_thumbnail_bytes)
                writeUses();
            if (m_bytes > m_options.max_thumbnail_bytes)
                removeOldest();
            transaction.commit();
            return true;
        });
    }

    std::optional<PhotoFacts> findFacts(const std::string & key) override
    {
        return guarded([&]() -> std::optional<PhotoFacts> {
            Database::Query query(*m_database, "SELECT capture_time FROM facts WHERE key = ?");
            if (!query.bind(key).next())
                return std::nullopt;
            PhotoFacts facts;
            if (!query.isNothing(0))
                facts.capture_time = std::chrono::local_seconds(std::chrono::seconds(query.number(0)));
            return facts;
        });
    }

    void storeFacts(const std::string & key, const PhotoFacts & facts) override
    {
        guarded([&] {
            Database::Query query(*m_database, "INSERT OR REPLACE INTO facts (key, capture_time) VALUES (?, ?)");
            query.bind(key);
            if (facts.capture_time)
                query.bind(facts.capture_time->time_since_epoch().count());
            else
                query.bindNothing();
            query.next();
            return true;
        });
    }
private:
    template <typename Function>
    auto guarded(Function function) -> decltype(function())
    {
        const std::lock_guard lock(m_mutex);
        if (m_given_up)
            return {};
        try
        {
            if (!m_database)
                open();
            auto result = function();
            m_busy = 0;
            return result;
        }
        catch (const DatabaseError & error)
        {
            handle(error);
        }
        return {};
    }

    void open()
    {
        std::error_code ignored;
        fs::create_directories(m_file.parent_path(), ignored);
        auto database = std::make_unique<Database>(m_file);
        const int64_t version = database->number("PRAGMA user_version");
        if (version != 0 && version != VERSION)
        {
            database.reset();
            removeFile();
            database = std::make_unique<Database>(m_file);
        }
        database->run("PRAGMA journal_mode = WAL");
        database->run("PRAGMA synchronous = NORMAL");
        database->run(LAYOUT);
        database->run(std::format("PRAGMA user_version = {}", VERSION).c_str());
        database->run(std::format("DELETE FROM facts WHERE id <= (SELECT max(id) FROM facts) - {}",
            m_options.max_facts).c_str());
        m_clock = database->number("SELECT max(used) FROM thumbnails");
        m_bytes = size_t(database->number("SELECT sum(bytes) FROM thumbnails"));
        m_uses.clear();
        m_database = std::move(database);
    }

    void handle(const DatabaseError & error)
    {
        if (error.isFull())
            return;
        if (error.isBusy())
        {
            if (++m_busy >= MAX_BUSY)
                giveUp(error);
        }
        else if (error.isDamage() && !m_replaced)
        {
            m_replaced = true;
            m_database.reset();
            removeFile();
            report(std::format("The cache for thumbnails was damaged and starts again: {}", error.what()));
        }
        else
            giveUp(error);
    }

    void giveUp(const DatabaseError & error)
    {
        m_given_up = true;
        m_database.reset();
        report(std::format("PixelLight works without the cache for thumbnails: {}", error.what()));
    }

    void report(const std::string & message) const
    {
        if (m_options.report)
            m_options.report(message);
    }

    void removeFile() const
    {
        std::error_code ignored;
        for (const char * suffix : {"", "-wal", "-shm"})
            fs::remove(fs::path(m_file) += suffix, ignored);
    }

    void writeUses()
    {
        for (const auto & [id, used] : m_uses)
            Database::Query(*m_database, "UPDATE thumbnails SET used = ? WHERE id = ?").bind(used).bind(id).next();
        m_uses.clear();
    }

    void removeOldest()
    {
        // another program can have changed the file
        size_t bytes = size_t(m_database->number("SELECT sum(bytes) FROM thumbnails"));
        const size_t wanted = m_options.max_thumbnail_bytes / 10 * 9;
        std::optional<int64_t> last_removed;
        {
            Database::Query oldest(*m_database, "SELECT used, bytes FROM thumbnails ORDER BY used");
            while (bytes > wanted && oldest.next())
            {
                last_removed = oldest.number(0);
                bytes -= size_t(oldest.number(1));
            }
        }
        if (last_removed)
            Database::Query(*m_database, "DELETE FROM thumbnails WHERE used <= ?").bind(*last_removed).next();
        m_bytes = bytes;
    }

    const fs::path m_file;
    const PhotoCacheOptions m_options;
    std::mutex m_mutex;
    std::unique_ptr<Database> m_database;
    int64_t m_clock = 0; /// counts the uses
    size_t m_bytes = 0;
    std::map<int64_t, int64_t> m_uses; /// not written yet
    int m_busy = 0;
    bool m_replaced = false;
    bool m_given_up = false;
};
}

std::string fileKey(const FileStamp & file)
{
    const std::u8string path = file.path.generic_u8string();
    return std::format("{}|{}|{}", std::string(path.begin(), path.end()), file.size, file.time);
}

std::string thumbnailKey(const FileStamp & file)
{
    return fileKey(file) + "|preview";
}

std::string thumbnailKey(const FileStamp & file, std::string_view edit, int image_version)
{
    return std::format("{}|edit|{}|{}", fileKey(file), image_version, edit);
}

fs::path defaultPhotoCacheFile()
{
#ifdef _WIN32
    const wchar_t * data = _wgetenv(L"LOCALAPPDATA");
    const fs::path folder = data ? fs::path(data) : fs::temp_directory_path();
#else
    const char * data = std::getenv("XDG_CACHE_HOME");
    const char * home = std::getenv("HOME");
    const fs::path folder = data ? fs::path(data) : home ? fs::path(home) / ".cache" : fs::temp_directory_path();
#endif
    return folder / "PixelLight" / "thumbnails.db";
}

std::unique_ptr<PhotoCache> openPhotoCache(fs::path file, PhotoCacheOptions options)
{
    return std::make_unique<DatabaseCache>(std::move(file), std::move(options));
}
}
