#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <model/photo.h>
#include "app/picture_source.h"
#include "gpu/device.h"
#include "logic/drive_threads.h"

namespace desktop
{
/// The pictures of JPEG files. Each one is the whole photo, so zooming and moving asks for nothing new. Belongs to the main
/// thread, never blocks it for long, and must end before the device.
class JpegPictures
{
public:
    /// The function is called from another thread.
    JpegPictures(gpu::Device & device, std::shared_ptr<model::PhotoSource> source, std::function<void(FinishedPicture)> answer);
    ~JpegPictures();
    JpegPictures(const JpegPictures &) = delete;
    JpegPictures & operator=(const JpegPictures &) = delete;

    /// A picture that may be unfinished is quick and just large enough for the output size, the other one has all pixels.
    /// Requests from before are dropped.
    void request(PictureRequest request, const model::PhotoId & photo, const model::PhotoInfo & info);
private:
    /// The drive can answer after the end of the window.
    struct Link
    {
        std::mutex mutex;
        gpu::Device * device;
        std::function<void(FinishedPicture)> answer;
        std::atomic<uint64_t> wanted = 0;
    };

    std::shared_ptr<model::PhotoSource> m_source;
    std::shared_ptr<Link> m_link;
    int32_t m_largest_side;
    DriveThreads m_drives;
};
}
