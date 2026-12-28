#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <core/workspace.h>
#include "app/part.h"
#include "logic/gallery.h"

namespace desktop
{
/// Calculates the sharpness of the shown photos while the user sorts by it, or of some photos in any order.
class SharpnessTasks final : public Part
{
public:
    explicit SharpnessTasks(const Shared & shared);
    ~SharpnessTasks() override;

    void addActions(Actions & actions) override;
    /// Only photos without a result.
    void start();
    void start(const std::vector<int> & photos);
    void stop();
    bool isRunning() const;
    /// Stops when the user shows other photos or another order.
    void update() override;
    void describe(WindowContent & content) const override;
private:
    void start(std::vector<model::PhotoId> photos, bool is_for_order);

    const Shared & m_shared;
    core::Workspace & m_workspace;
    Gallery & m_gallery;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    int m_subscription = 0;
    uint64_t m_job = 0; /// or 0
    uint64_t m_list = 0; /// of the gallery
    bool m_is_for_order = false;
    size_t m_done = 0;
    size_t m_total = 0;
};
}
