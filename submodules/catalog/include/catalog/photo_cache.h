#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace catalog
{
/// Changes when the file is written again.
struct FileStamp
{
    std::filesystem::path path; /// full real path
    uint64_t size = 0;
    int64_t time = 0;

    bool operator==(const FileStamp &) const = default;
};

std::string fileKey(const FileStamp & file);
/// For the preview stored in the file.
std::string thumbnailKey(const FileStamp & file);
/// For a picture of the renderer. The version is the one of the image maths.
std::string thumbnailKey(const FileStamp & file, std::string_view edit, int image_version);

struct PhotoFacts
{
    std::optional<std::chrono::local_seconds> capture_time;

    bool operator==(const PhotoFacts &) const = default;
};

/// What can be calculated again from the photos. A problem looks like an entry that is not there. Calls block, so they
/// belong on a worker, and can come from several workers at once.
class PhotoCache
{
public:
    virtual ~PhotoCache() = default;

    virtual std::optional<std::vector<std::byte>> findThumbnail(const std::string & key) = 0;
    virtual void storeThumbnail(const std::string & key, std::span<const std::byte> jpeg) = 0;
    /// The key is the one of the file.
    virtual std::optional<PhotoFacts> findFacts(const std::string & key) = 0;
    virtual void storeFacts(const std::string & key, const PhotoFacts & facts) = 0;
};

struct PhotoCacheOptions
{
    size_t max_thumbnail_bytes = size_t(512) << 20; /// then the least recently used ones go
    size_t max_facts = 200'000;
    /// Gets one message when something is wrong. Comes from any thread.
    std::function<void(const std::string &)> report = {};
};

/// thumbnails.db in the cache folder of the user.
std::filesystem::path defaultPhotoCacheFile();
/// The file is opened with the first call. A damaged one is replaced, and without a usable one nothing is kept.
std::unique_ptr<PhotoCache> openPhotoCache(std::filesystem::path file, PhotoCacheOptions options = {});
}
