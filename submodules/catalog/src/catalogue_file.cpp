#include "catalog/catalogue_file.h"

#include <map>
#include <utility>
#include <core/file_system.h>
#include <model/append.h>
#include "cache_file.h"
#include "catalog/photo_cache.h"

namespace fs = std::filesystem;

namespace catalog
{
namespace
{
constexpr int VERSION = 1;

/// The content of a file is known by its name, size and time, so it is found again in another folder.
constexpr const char * LAYOUT = R"(
CREATE TABLE IF NOT EXISTS folders (id INTEGER PRIMARY KEY, path TEXT NOT NULL UNIQUE);
CREATE TABLE IF NOT EXISTS contents (id INTEGER PRIMARY KEY, name TEXT NOT NULL, size INTEGER NOT NULL, time INTEGER NOT NULL,
    is_read INTEGER NOT NULL DEFAULT 0, capture_time INTEGER, camera TEXT, lens TEXT, iso INTEGER, shutter REAL, aperture REAL,
    focal_length REAL, is_measured INTEGER NOT NULL DEFAULT 0, sharpness REAL, UNIQUE (name, size, time));
CREATE TABLE IF NOT EXISTS photos (folder INTEGER NOT NULL, name TEXT NOT NULL, content INTEGER NOT NULL,
    has_edit INTEGER NOT NULL, is_edited INTEGER NOT NULL, rating INTEGER NOT NULL, flag INTEGER NOT NULL,
    PRIMARY KEY (folder, name)) WITHOUT ROWID;
CREATE INDEX IF NOT EXISTS photos_by_content ON photos (content);
)";

const std::string PHOTO_COLUMNS = "SELECT p.name, c.size, c.time, p.has_edit, p.is_edited, p.rating, p.flag, c.is_read, "
    "c.capture_time, c.camera, c.lens, c.iso, c.shutter, c.aperture, c.focal_length, c.is_measured, c.sharpness";
constexpr int PATH_COLUMN = 17; /// after those
const std::string PHOTOS_IN_FOLDER = PHOTO_COLUMNS + " FROM photos p JOIN contents c ON c.id = p.content WHERE p.folder = ? ORDER BY p.name";
/// All that begins with a folder and "/" is between it and the folder with the next character, "0".
const std::string NEWEST_INSIDE = PHOTO_COLUMNS + ", f.path FROM folders f JOIN photos p ON p.folder = f.id JOIN contents c ON c.id = p.content "
    "WHERE f.path = ?1 OR (f.path > ?2 || '/' AND f.path < ?2 || '0') ORDER BY c.capture_time DESC, f.path DESC, p.name DESC LIMIT ?3";

std::string keyOf(const fs::path & path)
{
    const std::u8string text = path.generic_u8string();
    return {text.begin(), text.end()};
}

fs::path toPath(const std::string & text)
{
    return fs::path(std::u8string(text.begin(), text.end())).make_preferred();
}

core::CataloguedPhoto readPhoto(const Database::Query & query, const fs::path & folder)
{
    const auto real = [&](int column) { return query.isNothing(column) ? std::nullopt : std::optional(query.real(column)); };
    core::CataloguedPhoto photo;
    photo.photo = {{folder / toPath(query.text(0))}, query.number(3) != 0, {int(query.number(5)), core::Flag(query.number(6))},
        query.number(4) != 0, uint64_t(query.number(1)), query.number(2)};
    if (query.number(7) != 0)
    {
        core::PhotoDetails & details = photo.facts.details.emplace();
        if (!query.isNothing(8))
            details.capture_time = std::chrono::local_seconds(std::chrono::seconds(query.number(8)));
        details.camera = query.text(9);
        details.lens = query.text(10);
        if (!query.isNothing(11))
            details.iso = int32_t(query.number(11));
        details.shutter_seconds = real(12);
        details.aperture = real(13);
        details.focal_length = real(14);
    }
    photo.facts.is_measured = query.number(15) != 0;
    if (const auto sharpness = real(16))
        photo.facts.sharpness = float(*sharpness);
    return photo;
}

std::vector<core::CataloguedPhoto> photosIn(Database & database, int64_t folder, const fs::path & path)
{
    std::vector<core::CataloguedPhoto> photos;
    Database::Query query(database, PHOTOS_IN_FOLDER.c_str());
    query.bind(folder);
    while (query.next())
        photos.push_back(readPhoto(query, path));
    return photos;
}

std::optional<int64_t> findFolder(Database & database, const fs::path & folder)
{
    Database::Query query(database, "SELECT id FROM folders WHERE path = ?");
    return query.bind(keyOf(folder)).next() ? std::optional(query.number(0)) : std::nullopt;
}

int64_t contentOf(Database & database, const core::PhotoFile & file)
{
    const std::string name = keyOf(file.path.filename());
    Database::Query(database, "INSERT OR IGNORE INTO contents (name, size, time) VALUES (?, ?, ?)")
        .bind(name).bind(int64_t(file.size)).bind(file.time).next();
    Database::Query query(database, "SELECT id FROM contents WHERE name = ? AND size = ? AND time = ?");
    query.bind(name).bind(int64_t(file.size)).bind(file.time).next();
    return query.number(0);
}

void removePhoto(Database & database, int64_t folder, const fs::path & name)
{
    Database::Query(database, "DELETE FROM photos WHERE folder = ? AND name = ?").bind(folder).bind(keyOf(name)).next();
}

template <typename T>
void bindOrNothing(Database::Query & query, const std::optional<T> & value)
{
    if (!value)
        query.bindNothing();
    else if constexpr (std::is_floating_point_v<T>)
        query.bind(double(*value));
    else
        query.bind(int64_t(*value));
}

void removeUnusedContents(Database & database)
{
    database.run("DELETE FROM contents WHERE id NOT IN (SELECT content FROM photos)");
}

class DatabaseCatalogue final : public core::PhotoCatalogue
{
public:
    DatabaseCatalogue(fs::path file, std::function<void(const std::string &)> report) :
        m_file({std::move(file), VERSION, LAYOUT, "catalogue of photos", std::move(report), removeUnusedContents})
    {
    }

    std::vector<core::KnownPhotoFacts> update(const fs::path & folder, std::span<const core::ListedPhoto> photos) override
    {
        auto facts = m_file.use([&](Database & database) {
            std::optional<int64_t> id = findFolder(database, folder);
            std::map<fs::path, core::CataloguedPhoto> known;
            if (id)
                for (core::CataloguedPhoto & photo : photosIn(database, *id, folder))
                    known.emplace(photo.photo.photo.path.filename(), std::move(photo));

            std::vector<core::KnownPhotoFacts> result(photos.size());
            std::vector<size_t> changed;
            for (size_t i = 0; i < photos.size(); ++i)
            {
                const auto same = known.find(photos[i].photo.path.filename());
                if (same != known.end() && core::fileOf(same->second.photo) == core::fileOf(photos[i]))
                    result[i] = std::move(same->second.facts);
                if (same == known.end() || !isSame(same->second.photo, photos[i]))
                    changed.push_back(i);
                if (same != known.end())
                    known.erase(same);
            }
            if (id && changed.empty() && known.empty())
                return result;

            Transaction transaction(database);
            if (!id)
            {
                Database::Query(database, "INSERT OR IGNORE INTO folders (path) VALUES (?)").bind(keyOf(folder)).next();
                id = findFolder(database, folder);
            }
            for (const auto & [name, photo] : known)
                removePhoto(database, *id, name);
            for (const size_t i : changed)
            {
                const core::ListedPhoto & photo = photos[i];
                Database::Query(database, "INSERT OR REPLACE INTO photos (folder, name, content, has_edit, is_edited, rating, flag) "
                    "VALUES (?, ?, ?, ?, ?, ?, ?)").bind(*id).bind(keyOf(photo.photo.path.filename()))
                    .bind(contentOf(database, core::fileOf(photo))).bind(int64_t(photo.has_edit)).bind(int64_t(photo.is_edited))
                    .bind(int64_t(photo.mark.rating)).bind(int64_t(photo.mark.flag)).next();
            }
            std::map<fs::path, core::CataloguedPhoto> now;
            for (core::CataloguedPhoto & photo : photosIn(database, *id, folder))
                now.emplace(photo.photo.photo.path.filename(), std::move(photo));
            for (const size_t i : changed)
                if (const auto photo = now.find(photos[i].photo.path.filename()); photo != now.end())
                    result[i] = std::move(photo->second.facts);
            transaction.commit();
            return result;
        });
        facts.resize(photos.size());
        return facts;
    }

    void keepFolders(const fs::path & root, const std::set<fs::path> & existing) override
    {
        m_file.use([&](Database & database) {
            std::vector<int64_t> gone;
            {
                Database::Query query(database, "SELECT id, path FROM folders");
                while (query.next())
                    if (const fs::path folder = toPath(query.text(1)); core::isInFolder(root, folder) && !existing.contains(folder))
                        gone.push_back(query.number(0));
            }
            if (gone.empty())
                return true;
            Transaction transaction(database);
            for (const int64_t folder : gone)
            {
                Database::Query(database, "DELETE FROM photos WHERE folder = ?").bind(folder).next();
                Database::Query(database, "DELETE FROM folders WHERE id = ?").bind(folder).next();
            }
            transaction.commit();
            return true;
        });
    }

    void storeDetails(const core::PhotoFile & file, const core::PhotoDetails & details) override
    {
        m_file.use([&](Database & database) {
            Transaction transaction(database);
            const int64_t content = contentOf(database, file);
            Database::Query query(database, "UPDATE contents SET is_read = 1, capture_time = ?, camera = ?, lens = ?, iso = ?, "
                "shutter = ?, aperture = ?, focal_length = ? WHERE id = ?");
            bindOrNothing(query, details.capture_time ? std::optional(int64_t(details.capture_time->time_since_epoch().count())) :
                std::nullopt);
            query.bind(details.camera).bind(details.lens);
            bindOrNothing(query, details.iso);
            bindOrNothing(query, details.shutter_seconds);
            bindOrNothing(query, details.aperture);
            bindOrNothing(query, details.focal_length);
            query.bind(content).next();
            transaction.commit();
            return true;
        });
    }

    void storeSharpness(const core::PhotoFile & file, std::optional<float> sharpness) override
    {
        m_file.use([&](Database & database) {
            Transaction transaction(database);
            const int64_t content = contentOf(database, file);
            Database::Query query(database, "UPDATE contents SET is_measured = 1, sharpness = ? WHERE id = ?");
            bindOrNothing(query, sharpness);
            query.bind(content).next();
            transaction.commit();
            return true;
        });
    }

    void storeEdit(const model::PhotoId & photo, bool has_edit, bool is_edited, const core::Mark & mark) override
    {
        m_file.use([&](Database & database) {
            if (const auto folder = findFolder(database, photo.path.parent_path()))
                Database::Query(database, "UPDATE photos SET has_edit = ?, is_edited = ?, rating = ?, flag = ? WHERE folder = ? AND name = ?")
                    .bind(int64_t(has_edit)).bind(int64_t(is_edited)).bind(int64_t(mark.rating)).bind(int64_t(mark.flag))
                    .bind(*folder).bind(keyOf(photo.path.filename())).next();
            return true;
        });
    }

    void move(const fs::path & photo, const fs::path & new_photo) override
    {
        m_file.use([&](Database & database) {
            const auto folder = findFolder(database, photo.parent_path());
            if (!folder)
                return true;
            Transaction transaction(database);
            if (const auto new_folder = new_photo.empty() ? std::nullopt : findFolder(database, new_photo.parent_path()))
            {
                const std::string name = keyOf(photo.filename()), new_name = keyOf(new_photo.filename());
                Database::Query(database, "INSERT OR IGNORE INTO contents (name, size, time, is_read, capture_time, camera, lens, iso, "
                    "shutter, aperture, focal_length, is_measured, sharpness) SELECT ?, c.size, c.time, c.is_read, c.capture_time, "
                    "c.camera, c.lens, c.iso, c.shutter, c.aperture, c.focal_length, c.is_measured, c.sharpness FROM photos p "
                    "JOIN contents c ON c.id = p.content WHERE p.folder = ? AND p.name = ?")
                    .bind(new_name).bind(*folder).bind(name).next();
                Database::Query(database, "INSERT OR REPLACE INTO photos (folder, name, content, has_edit, is_edited, rating, flag) "
                    "SELECT ?, n.name, n.id, p.has_edit, p.is_edited, p.rating, p.flag FROM photos p JOIN contents c ON c.id = p.content "
                    "JOIN contents n ON n.name = ? AND n.size = c.size AND n.time = c.time WHERE p.folder = ? AND p.name = ?")
                    .bind(*new_folder).bind(new_name).bind(*folder).bind(name).next();
            }
            removePhoto(database, *folder, photo.filename());
            transaction.commit();
            return true;
        });
    }

    std::vector<fs::path> folders() override
    {
        return m_file.use([](Database & database) {
            std::vector<fs::path> result;
            Database::Query query(database, "SELECT path FROM folders ORDER BY path");
            while (query.next())
                result.push_back(toPath(query.text(0)));
            return result;
        });
    }

    std::vector<core::CataloguedPhoto> find(const fs::path & root) override
    {
        return m_file.use([&](Database & database) {
            std::vector<std::pair<int64_t, fs::path>> folders;
            {
                Database::Query query(database, "SELECT id, path FROM folders ORDER BY path");
                while (query.next())
                    if (fs::path folder = toPath(query.text(1)); root.empty() || core::isInFolder(root, folder))
                        folders.push_back({query.number(0), std::move(folder)});
            }
            std::vector<core::CataloguedPhoto> photos;
            for (const auto & [id, folder] : folders)
                model::append(photos, photosIn(database, id, folder));
            return photos;
        });
    }

    std::vector<core::CataloguedPhoto> findNewest(const fs::path & root, size_t limit) override
    {
        return m_file.use([&](Database & database) {
            const std::string key = keyOf(root);
            std::vector<core::CataloguedPhoto> photos;
            Database::Query query(database, NEWEST_INSIDE.c_str());
            query.bind(key).bind(key.ends_with('/') ? key.substr(0, key.size() - 1) : key).bind(int64_t(limit));
            while (query.next())
                photos.push_back(readPhoto(query, toPath(query.text(PATH_COLUMN))));
            return photos;
        });
    }
private:
    static bool isSame(const core::ListedPhoto & a, const core::ListedPhoto & b)
    {
        return a.has_edit == b.has_edit && a.is_edited == b.is_edited && a.mark == b.mark && a.size == b.size && a.time == b.time;
    }

    CacheFile m_file;
};
}

fs::path defaultCatalogueFile()
{
    return defaultPhotoCacheFile().parent_path() / "catalogue.db";
}

std::shared_ptr<core::PhotoCatalogue> openCatalogue(fs::path file, std::function<void(const std::string &)> report)
{
    return std::make_shared<DatabaseCatalogue>(std::move(file), std::move(report));
}
}
