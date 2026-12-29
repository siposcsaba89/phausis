#include "catalog/photo_cache.h"

#include <cstdlib>
#include <format>
#include <map>
#include <system_error>
#include <utility>
#include <model/program_name.h>
#include "cache_file.h"

namespace fs = std::filesystem;

namespace catalog
{
namespace
{
/// Raised when the layout or the content of the thumbnails changes.
constexpr int VERSION = 1;
constexpr size_t MAX_WAITING_USES = 200;

constexpr const char * LAYOUT = R"(
CREATE TABLE IF NOT EXISTS thumbnails (id INTEGER PRIMARY KEY, key TEXT NOT NULL UNIQUE, bytes INTEGER NOT NULL,
    used INTEGER NOT NULL, jpeg BLOB NOT NULL);
CREATE INDEX IF NOT EXISTS thumbnails_by_use ON thumbnails (used, bytes);
DROP TABLE IF EXISTS facts;
)";

class DatabaseCache final : public PhotoCache
{
public:
    DatabaseCache(fs::path file, PhotoCacheOptions options) :
        m_options(std::move(options)),
        m_file({std::move(file), VERSION, LAYOUT, "cache for thumbnails", m_options.report, [this](Database & database) { readSums(database); }})
    {
    }

    ~DatabaseCache() override
    {
        if (m_file.isOpen())
            m_file.use([this](Database & database) {
                writeUses(database);
                return true;
            });
    }

    std::optional<std::vector<std::byte>> findThumbnail(const std::string & key) override
    {
        return m_file.use([&](Database & database) -> std::optional<std::vector<std::byte>> {
            Database::Query query(database, "SELECT id, jpeg FROM thumbnails WHERE key = ?");
            if (!query.bind(key).next())
                return std::nullopt;
            m_uses[query.number(0)] = ++m_clock;
            return query.bytes(1);
        });
    }

    bool hasThumbnail(const std::string & key) override
    {
        return m_file.use([&](Database & database) {
            Database::Query query(database, "SELECT 1 FROM thumbnails WHERE key = ?");
            return query.bind(key).next();
        });
    }

    void storeThumbnail(const std::string & key, std::span<const std::byte> jpeg) override
    {
        m_file.use([&](Database & database) {
            Transaction transaction(database);
            Database::Query(database, "INSERT OR REPLACE INTO thumbnails (key, bytes, used, jpeg) VALUES (?, ?, ?, ?)")
                .bind(key).bind(int64_t(jpeg.size())).bind(++m_clock).bind(jpeg).next();
            m_bytes += jpeg.size();
            if (m_uses.size() >= MAX_WAITING_USES || m_bytes > m_options.max_thumbnail_bytes)
                writeUses(database);
            if (m_bytes > m_options.max_thumbnail_bytes)
                removeOldest(database);
            transaction.commit();
            return true;
        });
    }

private:
    void readSums(Database & database)
    {
        m_clock = database.number("SELECT max(used) FROM thumbnails");
        m_bytes = size_t(database.number("SELECT sum(bytes) FROM thumbnails"));
        m_uses.clear();
    }

    void writeUses(Database & database)
    {
        for (const auto & [id, used] : m_uses)
            Database::Query(database, "UPDATE thumbnails SET used = ? WHERE id = ?").bind(used).bind(id).next();
        m_uses.clear();
    }

    void removeOldest(Database & database)
    {
        // another program can have changed the file
        size_t bytes = size_t(database.number("SELECT sum(bytes) FROM thumbnails"));
        const size_t wanted = m_options.max_thumbnail_bytes / 10 * 9;
        std::optional<int64_t> last_removed;
        {
            Database::Query oldest(database, "SELECT used, bytes FROM thumbnails ORDER BY used");
            while (bytes > wanted && oldest.next())
            {
                last_removed = oldest.number(0);
                bytes -= size_t(oldest.number(1));
            }
        }
        if (last_removed)
            Database::Query(database, "DELETE FROM thumbnails WHERE used <= ?").bind(*last_removed).next();
        m_bytes = bytes;
    }

    const PhotoCacheOptions m_options;
    int64_t m_clock = 0; /// counts the uses
    size_t m_bytes = 0;
    std::map<int64_t, int64_t> m_uses; /// not written yet
    CacheFile m_file;
};
}

namespace
{
std::string fileKey(const FileStamp & file)
{
    const std::u8string path = file.path.generic_u8string();
    return std::format("{}|{}|{}", std::string(path.begin(), path.end()), file.size, file.time);
}
}

std::string thumbnailKey(const FileStamp & file)
{
    return fileKey(file) + "|preview in sRGB";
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
    const fs::path folder = data && fs::path(data).is_absolute() ? fs::path(data) : home ? fs::path(home) / ".cache" : fs::temp_directory_path();
#endif
    return folder / model::PROGRAM_NAME / "thumbnails.db";
}

std::unique_ptr<PhotoCache> openPhotoCache(fs::path file, PhotoCacheOptions options)
{
    return std::make_unique<DatabaseCache>(std::move(file), std::move(options));
}
}
