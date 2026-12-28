#pragma once

#include <cstdint>
#include <optional>
#include <model/render.h>

namespace desktop
{
/// Decides when the window needs another picture, and numbers the requests.
class PictureRequests
{
public:
    /// The number of the new request, or nothing when the last one asked for the same picture.
    std::optional<uint64_t> next(uint64_t photo_number, const model::RenderRequest & request);
    /// The number of a request for the same picture with its detail work.
    uint64_t nextFinished();
    /// The next request counts as another picture in any case.
    void askAgain();
    uint64_t last() const;
private:
    struct Asked
    {
        uint64_t photo_number;
        model::RenderRequest request;
    };

    uint64_t m_last = 0;
    std::optional<Asked> m_asked;
};

/// The same settings, whatever part of the photo it is.
bool haveSameLook(const model::RenderRequest & request, const model::RenderRequest & other);
/// The same part of the photo in the same size with the same settings.
bool asksForSame(const model::RenderRequest & request, const model::RenderRequest & other);

enum class PictureCost
{
    Low,
    Copied, /// to the graphics chip
    SlowChip
};
/// While something moves, a picture is smaller when its cost is not low or when it has more pixels than the device can do.
model::Size pictureSize(model::Size visible, PictureCost cost, bool moving, double most_pixels);
}
