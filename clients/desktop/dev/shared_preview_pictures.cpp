#include "dev/shared_preview_pictures.h"

#include "dev/foreign_writer.h"

namespace desktop::dev
{
SharedPreviewPictures::SharedPreviewPictures(gpu::Graphics & graphics, std::shared_ptr<model::Renderer> renderer,
    std::function<void()> on_ready) :
    m_device(graphics.device()),
    m_images(graphics.sharedPictures()),
    m_on_ready(std::move(on_ready)),
    m_memory(std::move(renderer),
        [this] {
            const std::lock_guard lock(m_mutex);
            m_ready = true;
            m_changed.notify_all();
        }),
    m_thread([this] { loop(); })
{
}

SharedPreviewPictures::~SharedPreviewPictures()
{
    {
        const std::lock_guard lock(m_mutex);
        m_stop = true;
        m_changed.notify_all();
    }
    m_images->stop();
    m_thread.join();
}

void SharedPreviewPictures::request(PictureRequest request)
{
    m_memory.request(std::move(request));
}

std::optional<FinishedPicture> SharedPreviewPictures::take()
{
    return m_shared.take();
}

bool SharedPreviewPictures::hasPicture() const
{
    return m_shared.isWaiting();
}

bool SharedPreviewPictures::copies() const
{
    return false;
}

void SharedPreviewPictures::loop()
{
    std::optional<ForeignWriter> writer;
    while (true)
    {
        {
            std::unique_lock lock(m_mutex);
            m_changed.wait(lock, [this] { return m_stop || m_ready; });
            if (m_stop)
                return;
            m_ready = false;
        }
        std::optional<FinishedPicture> finished = m_memory.take();
        if (!finished)
            continue;
        if (finished->picture)
        {
            try
            {
                if (!writer)
                    writer.emplace(m_device);
                const model::Image & pixels = std::get<model::Image>(*finished->picture);
                std::shared_ptr<gpu::SharedPicture> image = m_images->take(pixels.size);
                if (!image)
                    return;
                writer->write(*image, pixels);
                finished->picture = gpu::Picture(std::move(image));
            }
            catch (const gpu::Failure & failure)
            {
                finished->picture = std::unexpected(model::Error{model::ErrorCode::GpuFailure, failure.what()});
            }
        }
        const uint64_t number = finished->number;
        if (m_shared.put(number, std::move(*finished)))
            m_on_ready();
    }
}
}
