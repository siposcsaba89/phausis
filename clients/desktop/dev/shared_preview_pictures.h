#pragma once

#include <condition_variable>
#include <mutex>
#include <thread>
#include "app/picture_source.h"

namespace desktop::dev
{
/// Tests the way over shared images as the module render will use it, but with pictures of the test renderer and a second
/// Vulkan device instead of OpenCL.
class SharedPreviewPictures final : public PictureSource
{
public:
    SharedPreviewPictures(gpu::Graphics & graphics, std::shared_ptr<model::Renderer> renderer,
        std::function<void()> on_ready);
    ~SharedPreviewPictures() override;

    void request(PictureRequest request) override;
    std::optional<FinishedPicture> take() override;
    bool hasPicture() const override;
    bool copies() const override;
private:
    void loop();

    gpu::Device & m_device;
    std::shared_ptr<gpu::SharedPictures> m_images;
    std::function<void()> m_on_ready;
    Newest<FinishedPicture> m_shared;
    std::mutex m_mutex;
    std::condition_variable m_changed;
    bool m_stop = false;
    bool m_ready = false;
    RendererPictures m_memory;
    std::jthread m_thread;
};
}
