#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <core/workspace.h>
#include "logic/actions.h"
#include "logic/gallery.h"
#include "logic/messages.h"
#include "logic/texts.h"
#include "logic/window_content.h"

namespace desktop
{
/// Calculates the sharpness of the shown photos while the user sorts by it. Belongs to the main thread. It must end
/// before all it was given.
class SharpnessTasks
{
public:
    SharpnessTasks(core::Workspace & workspace, Gallery & gallery, std::function<void()> on_change);
    ~SharpnessTasks();
    SharpnessTasks(const SharpnessTasks &) = delete;
    SharpnessTasks & operator=(const SharpnessTasks &) = delete;

    void addActions(Actions & actions);
    /// Only photos without a result.
    void start();
    void stop();
    bool isRunning() const;
    /// Stops when the user shows other photos or another order.
    void update();
    void describe(WindowContent & content, const Texts & texts) const;
private:
    core::Workspace & m_workspace;
    Gallery & m_gallery;
    std::function<void()> m_on_change;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    int m_subscription = 0;
    uint64_t m_job = 0; /// or 0
    uint64_t m_list = 0; /// of the gallery
    size_t m_done = 0;
    size_t m_total = 0;
};
}
