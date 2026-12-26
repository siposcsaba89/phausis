#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>
#include <catalog/photo_cache.h>
#include <color/geometry.h>
#include <model/error.h>
#include <model/image.h>
#include <model/image_writer.h>
#include <model/photo.h>
#include <model/render.h>

namespace desktop
{
struct ThumbnailServices
{
    std::shared_ptr<model::PhotoSource> source;
    std::shared_ptr<model::Renderer> renderer;
    std::shared_ptr<model::ImageWriter> writer;
    std::function<model::Result<model::Image>(std::span<const std::byte>)> decode;
    int image_version = 0; /// of the pictures the renderer makes
    std::shared_ptr<catalog::PhotoCache> cache;
    std::shared_ptr<core::PhotoCatalogue> catalogue = {}; /// optional
};

struct ThumbnailId
{
    uint64_t list = 0;
    int photo = 0;
    int version = 0;

    bool operator==(const ThumbnailId &) const = default;
};

/// How an edited photo looks.
struct EditLook
{
    std::string text; /// for the key in the cache
    model::RenderRequest request;
};

struct ThumbnailJob
{
    ThumbnailId id;
    catalog::FileStamp file;
    std::shared_ptr<const EditLook> look; /// null for the preview stored in the file
    bool only_cached = false;
};

/// Upright, with three colours.
struct Thumbnail
{
    model::Image full;
    model::Image half; /// for small cells
};

/// A picture that is not larger than a thumbnail, with its version for small cells.
Thumbnail withHalf(model::Image image);
/// Of a photo on a camera or card, for the window.
model::Result<Thumbnail> prepared(model::StoredThumbnail stored);

struct ThumbnailResult
{
    ThumbnailId id;
    model::Result<Thumbnail> thumbnail;
    bool has_no_preview = false; /// the photo itself can be read
};

struct FactsJob
{
    uint64_t list = 0;
    int photo = 0;
    catalog::FileStamp file;
};

struct FactsResult
{
    uint64_t list = 0;
    int photo = 0;
    std::optional<core::PhotoDetails> details; /// empty when the photo cannot be read
};

/// Reads, renders and stores thumbnails on its own threads. Belongs to the main thread.
class ThumbnailLoader
{
public:
    static constexpr int32_t SIZE = 320; /// of the longest side
    static constexpr int32_t RENDERED_SIZE = SIZE * 4; /// then an area filter makes it smaller

    /// The function is called from any thread when there are new results.
    ThumbnailLoader(ThumbnailServices services, std::function<void()> on_ready);
    /// Waits for the files that are being read.
    ~ThumbnailLoader();
    ThumbnailLoader(const ThumbnailLoader &) = delete;
    ThumbnailLoader & operator=(const ThumbnailLoader &) = delete;

    /// The most important first. They replace all jobs that have not started.
    void want(std::vector<ThumbnailJob> jobs);
    /// Photos whose stored previews go only into the cache, after everything else and one at a time. They replace the ones
    /// before. Nobody hears about them.
    void prepare(std::vector<catalog::FileStamp> files);
    /// Whether they may be read now. The ones that are left stay.
    void allowPreparing(bool is_allowed);
    bool isPrepared() const;
    /// They wait until there are no thumbnails to load.
    void readFacts(std::vector<FactsJob> jobs);
    /// Only one signal comes for all facts that wait for this.
    void forgetAll();

    std::vector<ThumbnailResult> take(size_t limit);
    std::vector<FactsResult> takeFacts();
    bool hasThumbnails() const;
    bool hasFacts() const;
    /// Nothing is waiting, running or ready.
    bool isIdle() const;
private:
    struct State;

    std::shared_ptr<State> m_state; /// the renderer can answer after the end of the window
    std::vector<std::jthread> m_threads;
};
}
