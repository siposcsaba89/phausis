#pragma once

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include "app/picture_source.h"
#include "logic/compare_line.h"
#include "logic/picture_requests.h"

namespace desktop
{
/// The photo before its edits and with them, side by side. Both sides always show the same part of the photo: a new part
/// appears when the pictures of both sides are there, and until then the old ones move with the photo.
class Comparison
{
public:
    using Side = gpu::PictureSide;

    /// The source of the edited side is also used without a comparison.
    Comparison(std::shared_ptr<model::Renderer> renderer, PictureSource & edited, std::function<void()> on_ready);

    /// Answers to older requests are of no use.
    void start(uint64_t last_edited);
    struct Left
    {
        std::optional<FinishedPicture> edited; /// on the screen, only as images of the graphics chip
        std::optional<FinishedPicture> before;
        std::optional<FinishedPicture> late; /// a newer one of the edited side that waited for the other side
    };
    Left stop();
    bool isOn() const;
    /// Both sides are on the screen.
    bool isShown() const;
    /// Always, except when something is wrong.
    bool showsOnePart() const;
    uint64_t shownBefore() const; /// the number of its picture
    CompareLine & line();
    const CompareLine & line() const;

    /// Tells the renderer which detail work it needs for both sides.
    void prepare(const model::RenderRequest & edited, const model::RenderRequest & before);
    PictureRequests & requestsBefore();
    void request(Side side, PictureRequest request);
    /// Instead of a request, for a picture that is there already. It has the number of the request.
    void put(Side side, FinishedPicture picture);
    /// The same picture with its detail work.
    void finish(Side side, PictureRequests & requests);

    /// Before both pictures are there no others are asked for. Otherwise none would ever be ready while the photo moves.
    bool isWaiting() const;
    /// Also for the detail work.
    bool isBusy() const;
    /// Takes what the renderer has finished.
    void collect();
    /// There is something new, and both sides show the same part of the photo. Or a picture has failed.
    bool isReady() const;
    struct Pair
    {
        std::optional<FinishedPicture> edited; /// empty when it stays as it is
        std::optional<FinishedPicture> before;
    };
    Pair take();
private:
    struct Half
    {
        PictureSource * source;
        PictureRequest asked;
        uint64_t first = 0; /// of this comparison
        uint64_t quick = 0; /// the last request for another picture, not for detail work
        uint64_t last = 0;
        uint64_t answered = 0;
        std::optional<FinishedPicture> waiting;
        std::optional<FinishedPicture> shown; /// without its pixels when they are not on the graphics chip

        const std::optional<FinishedPicture> & newest() const { return waiting ? waiting : shown; }
    };

    Half & half(Side side);
    std::optional<FinishedPicture> takeFrom(Half & half);

    std::shared_ptr<model::Renderer> m_renderer;
    PictureSource m_before;
    PictureRequests m_before_requests;
    std::array<Half, 2> m_halves;
    CompareLine m_line;
    bool m_is_on = false;
    std::optional<model::RenderRequest> m_told_edited;
    std::optional<model::RenderRequest> m_told_before;
};
}
