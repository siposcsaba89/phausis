#pragma once

#include <memory>
#include <optional>
#include <core/workspace.h>
#include <model/render.h>

namespace desktop
{
/// Gives back the graphics memory of the open photo when the user stays in the gallery. The document, its edits and the undo
/// stay, and the editor loads the photo again.
class RestingPhoto
{
public:
    explicit RestingPhoto(std::shared_ptr<model::Renderer> renderer);

    /// True once, when the memory was given back.
    bool update(bool is_resting);
    std::optional<core::Time> nextDeadline() const;
private:
    std::shared_ptr<model::Renderer> m_renderer;
    std::optional<core::Time> m_since;
    bool m_is_released = false;
};
}
