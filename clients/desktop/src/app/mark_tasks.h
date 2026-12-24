#pragma once

#include <core/photo_changes.h>
#include <core/workspace.h>
#include "app/part.h"

namespace desktop
{
/// Gives photos stars and flags. Also those given in the editor are taken back in the gallery, because they are no part
/// of the edit.
class MarkTasks final : public Part
{
public:
    using Photos = Shared::Photos;

    explicit MarkTasks(const Shared & shared);

    void addActions(Actions & actions) override;
    /// 1 to 5, of a photo of the gallery or of all selected ones when it is one of them. The last star again takes all away.
    void clickStar(int photo, int star);
    /// Of the open photo, or of the current one in the gallery.
    void clickStar(int star);
    void set(const Photos & photos, const core::MarkPatch & patch);
private:
    core::Flag shownFlag() const;

    const Shared & m_shared;
};
}
