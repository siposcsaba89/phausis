#include "app/graphics_tasks.h"

#include <algorithm>
#include <log/log.h>
#include "system/system.h"

namespace desktop
{
GraphicsTasks::GraphicsTasks(const Shared & shared, gpu::Graphics & graphics) :
    m_shared(shared), m_chips(graphics.choices()), m_used(graphics.device().info())
{
}

void GraphicsTasks::choose(const common::GraphicsChip & chip)
{
    logging::info("Graphics chip for the next start: {}", chip.id.empty() ? "automatic" : chip.name);
    m_shared.settings.change([chip](common::Settings & settings) { settings.graphics_chip = chip; });
    m_shared.redraw();
}

std::string GraphicsTasks::noteFor(const Texts & texts) const
{
    const common::GraphicsChip & chosen = m_shared.settings.now().graphics_chip;
    std::string used = texts("graphics.used", {{"name", m_used.name}});
    if (chosen.id.empty())
        used = texts("graphics.automatic_note") + " " + used;
    if (!chosen.id.empty() && !std::ranges::contains(m_chips, chosen.id, &gpu::DeviceInfo::id))
        return texts("graphics.missing", {{"name", chosen.name}}) + " " + used;
    const gpu::DeviceInfo * next = gpu::chooseDevice(m_chips, chosen.id, !system::hasSparePower());
    return next && next->id != m_used.id ? used + " " + texts("graphics.next_start", {{"name", next->name}}) : used;
}

std::vector<DialogField> GraphicsTasks::settings(const Texts & texts)
{
    const common::GraphicsChip chosen = m_shared.settings.now().graphics_chip;
    if (m_chips.size() < 2 && chosen.id.empty())
        return {};
    return {{.label = texts("graphics.title"), .note = noteFor(texts),
        .choice = chosen.id.empty() ? texts("graphics.automatic") : chosen.name,
        .list = [this, chosen, &texts] {
            std::vector<MenuItem> items{{.label = texts("graphics.automatic"), .action = [this] { choose({}); },
                .is_chosen = chosen.id.empty()}};
            for (const gpu::DeviceInfo & chip : m_chips)
                items.push_back({.label = chip.name,
                    .action = [this, choice = common::GraphicsChip{chip.id, chip.name}] { choose(choice); },
                    .is_chosen = chip.id == chosen.id});
            return items;
        }}};
}
}
