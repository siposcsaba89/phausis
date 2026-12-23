#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <model/render.h>
#include "gpu/graphics.h"
#include "logic/newest.h"

namespace desktop
{
struct PictureRequest
{
    uint64_t number = 0; /// grows with every request
    uint64_t photo_number = 0;
    model::RenderRequest render;
};

struct FinishedPicture
{
    uint64_t number = 0;
    uint64_t photo_number = 0;
    model::Rect region;
    model::Result<gpu::Picture> picture;
};

/// Where the picture of the photo comes from: a copy in memory or an image shared with the renderer. Belongs to the main
/// thread and never blocks it.
class PictureSource
{
public:
    virtual ~PictureSource() = default;

    virtual void request(PictureRequest request) = 0;
    /// The newest finished picture, once. Pictures never come in the wrong order, but some are left out.
    virtual std::optional<FinishedPicture> take() = 0;
    virtual bool hasPicture() const = 0;
    /// Each picture is copied to the graphics chip, so size costs time.
    virtual bool copies() const = 0;
};

/// Pictures in memory. It works on every computer.
class RendererPictures final : public PictureSource
{
public:
    /// The function is called from any thread when a picture is ready.
    RendererPictures(std::shared_ptr<model::Renderer> renderer, std::function<void()> on_ready);

    void request(PictureRequest request) override;
    std::optional<FinishedPicture> take() override;
    bool hasPicture() const override;
    bool copies() const override;
private:
    struct Results
    {
        Newest<FinishedPicture> newest;
        std::function<void()> on_ready;
    };

    std::shared_ptr<model::Renderer> m_renderer;
    std::shared_ptr<Results> m_results; /// a completion can come after the end of the window
};
}
