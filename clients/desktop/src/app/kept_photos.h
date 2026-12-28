#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>
#include <app/alive.h>
#include <app/part.h>
#include <app/preview_pictures.h>
#include <gpu/device.h>
#include <model/render.h>

namespace desktop
{
/// Photos of the gallery that are rendered once as a whole, in full size and with their saved edits, for every zoom and place. Visible pictures
/// go first. Belongs to the main thread, never blocks it, and must end before the device.
class KeptPhotos
{
public:
    static constexpr size_t MOST = 3;

    /// The version grows with every edit.
    struct Wanted
    {
        std::filesystem::path photo;
        int version = 0;

        bool operator==(const Wanted &) const = default;
    };

    /// The function is called from another thread when a photo is ready.
    KeptPhotos(const Shared & shared, gpu::Device & device, std::function<void()> on_ready);
    ~KeptPhotos();
    KeptPhotos(const KeptPhotos &) = delete;
    KeptPhotos & operator=(const KeptPhotos &) = delete;

    /// At most MOST, the first one is rendered first. All others are dropped.
    void want(const std::vector<Wanted> & photos);
    /// It was asked for, also when it cannot be rendered.
    bool has(const Wanted & photo) const;
    /// Null while it is not there.
    PreviewPictures::Picture find(const Wanted & photo) const;
private:
    struct Entry
    {
        uint64_t number = 0;
        Wanted photo;
        model::ViewId view;
        PreviewPictures::Picture picture = {};
    };
    /// The renderer can answer after the end of this object.
    struct Link
    {
        bool isWanted(uint64_t number) const;
        void finish(uint64_t number, model::Result<model::RenderResult> result);

        mutable std::mutex mutex; /// of the entries
        std::vector<Entry> entries;
        std::mutex device_mutex;
        gpu::Device * device;
        std::function<void()> on_ready;
    };

    void start(const Entry & entry);

    const Shared & m_shared;
    Alive m_alive;
    std::shared_ptr<Link> m_link;
    int32_t m_largest_side;
    uint64_t m_number = 0;
};
}
