#pragma once

#include <string>
#include <vector>
#include "app/part.h"
#include "gpu/graphics.h"

namespace desktop
{
/// The setting for the graphics chip. Another one is used from the next start on.
class GraphicsTasks final : public Part
{
public:
    GraphicsTasks(const Shared & shared, gpu::Graphics & graphics);

    std::vector<DialogField> settings(const Texts & texts) override;
private:
    void choose(const common::GraphicsChip & chip);
    std::string noteFor(const Texts & texts) const;

    const Shared & m_shared;
    const std::vector<gpu::DeviceInfo> m_chips;
    const gpu::DeviceInfo m_used;
};
}
