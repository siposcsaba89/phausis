#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <model/render.h>
#include "logic/histogram.h"
#include "logic/newest.h"
#include "logic/picture_requests.h"

namespace desktop
{
/// The histogram of what goes into the tone curve. It needs a small picture of its own, but only when something else
/// than the curve has changed. Belongs to the main thread and never blocks it.
class ToneSource
{
public:
    struct Tones
    {
        uint64_t photo_number = 0;
        HistogramShape shape;
    };

    /// The function is called from any thread when there is a result.
    ToneSource(std::shared_ptr<model::Renderer> renderer, std::function<void()> on_ready);

    /// The request is one for the window, with any curve.
    void request(uint64_t photo_number, model::RenderRequest request);
    std::optional<Tones> take();
    bool hasTones() const;
    /// The last request has no result yet, or nobody has taken it.
    bool isBusy() const;
private:
    struct Results
    {
        Newest<Tones> newest;
        std::function<void()> on_ready;
        std::atomic<uint64_t> finished = 0;
    };

    std::shared_ptr<model::Renderer> m_renderer;
    std::shared_ptr<Results> m_results; /// a completion can come after the end of the window
    PictureRequests m_requests;
};
}
