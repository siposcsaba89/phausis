#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>
#include <model/photo.h>
#include "gpu/device.h"
#include "gpu/photo_texture.h"
#include "logic/drive_threads.h"

namespace desktop
{
/// The pictures that cameras store in photos, upright, in sRGB and large enough for a window. Belongs to the main thread, never
/// blocks it for long, and must end before the device.
class PreviewPictures
{
public:
    struct Stored
    {
        std::shared_ptr<gpu::PhotoTexture> texture;
        model::Size photo; /// upright

        /// Practically as many pixels as the photo. Cameras cut off a small border.
        bool isFullSize() const;
    };
    using Picture = std::shared_ptr<const Stored>;
    struct Wanted
    {
        std::filesystem::path photo;
        int version = 0;
        model::Size window;
    };

    /// The function is called from another thread when a picture has arrived.
    PreviewPictures(gpu::Device & device, std::shared_ptr<model::PhotoSource> source, std::function<void()> on_ready);
    ~PreviewPictures();
    PreviewPictures(const PreviewPictures &) = delete;
    PreviewPictures & operator=(const PreviewPictures &) = delete;

    /// The first one is read first. All others are dropped.
    void want(const std::vector<Wanted> & photos);
    /// Null while it is not there.
    const model::Result<Picture> * find(const Wanted & photo) const;
    bool isIdle() const;
private:
    struct Entry
    {
        uint64_t number = 0;
        Wanted photo;
        std::optional<model::Result<Picture>> picture = {};
        bool is_largest = false; /// the file has no larger one

        bool serves(const Wanted & wanted) const;
    };
    /// The drive can answer after the end of the window.
    struct Link
    {
        bool isWanted(uint64_t number) const;

        mutable std::mutex mutex; /// of the entries
        std::vector<Entry> entries;
        std::mutex device_mutex;
        gpu::Device * device;
        std::function<void()> on_ready;
    };

    std::shared_ptr<model::PhotoSource> m_source;
    std::shared_ptr<Link> m_link;
    int32_t m_largest_side;
    uint64_t m_number = 0;
    DriveThreads m_drives;
};
}
