#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <catalog/photo_cache.h>
#include <core/workspace.h>
#include <model/image.h>
#include <model/metadata.h>
#include "logic/drive_threads.h"
#include "logic/gallery.h"
#include "logic/texts.h"
#include "logic/window_content.h"

namespace desktop
{
struct CaptureData
{
    model::Metadata metadata;
    model::Size size; /// upright, without the crop of the user
};

/// What the camera wrote into one photo. The file is read only when the user stays on it for a moment. Belongs to the
/// main thread, and must end before the workspace.
class PhotoData
{
public:
    static constexpr std::chrono::milliseconds PAUSE{150};

    PhotoData(core::Workspace & workspace, std::function<void()> on_change);
    PhotoData(const PhotoData &) = delete;
    PhotoData & operator=(const PhotoData &) = delete;

    /// Null for none.
    void show(const catalog::FileStamp * file);
    void update();
    std::optional<core::Time> nextDeadline() const;
    bool isIdle() const;

    /// Those of the photo before until the ones of this photo are known.
    const std::optional<CaptureData> & data() const;
    bool isKnown(const catalog::FileStamp & file) const;
private:
    void read();
    void take(std::optional<CaptureData> data);

    core::Workspace & m_workspace;
    std::function<void()> m_on_change;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    std::shared_ptr<std::atomic<uint64_t>> m_wanted = std::make_shared<std::atomic<uint64_t>>(0);
    std::optional<catalog::FileStamp> m_file;
    std::optional<CaptureData> m_data;
    bool m_is_known = false;
    std::optional<core::Time> m_read_at;
    DriveThreads m_drives;
};

/// Such as 1/250 s.
std::string shutterText(const Texts & texts, double seconds);
/// Date, exposure, camera and lens in one line, the most important first. Only what is known already.
std::string photoDetailsLine(const Texts & texts, const GalleryPhoto & photo, const PhotoData & data);
void describePhotoData(WindowContent & content, const Texts & texts, const Gallery & gallery, const PhotoData & data);
}
