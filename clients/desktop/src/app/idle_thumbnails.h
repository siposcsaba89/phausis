#pragma once

#include <optional>
#include "logic/gallery.h"

namespace desktop
{
/// Lets the gallery prepare the thumbnails of photos that are out of sight while the user does nothing. Not on battery.
class IdleThumbnails
{
public:
    explicit IdleThumbnails(Gallery & gallery);

    /// The user did something, or the graphics chip or the disk is needed for something else.
    void pause();
    void update(bool is_allowed);
    /// Empty when nothing is left to prepare.
    std::optional<core::Time> nextDeadline() const;
private:
    Gallery & m_gallery;
    std::optional<core::Time> m_next;
};
}
