#include "app/panel_tasks.h"

#include <utility>
#include "app/ui.h"

namespace desktop
{
PanelTasks::PanelTasks(const Shared & shared, CurveTool & curve, PhotoCounts & counts, OverviewMap & map) :
    m_shared(shared), m_curve(curve), m_counts(counts), m_map(map)
{
    const common::EditorSettings & saved = shared.settings.now().editor;
    if (const auto background = findCurveBackground(saved.curve_background))
        curve.setBackground(*background);
    if (const auto area = findCountedArea(saved.histogram_area))
        counts.setArea(*area);
    map.turnOn(saved.map_shown);
    if (saved.folded)
        m_folded = *saved.folded;
    m_order = saved.section_order;
    m_saved = toSave();
}

std::vector<DialogField> PanelTasks::settings(const Texts & texts)
{
    return {{.label = texts("settings_window.section_order"),
        .note = texts("settings_window.section_order_note"),
        .button = texts("menu.original_order"),
        .press = [this] {
            m_order.clear();
            m_shared.redraw();
        }}};
}

void PanelTasks::toggleSection(const std::string & id)
{
    if (std::erase(m_folded, id) == 0)
        m_folded.push_back(id);
}

void PanelTasks::openGroup(const std::string & id)
{
    m_group = m_group == id ? std::string() : id;
}

bool PanelTasks::closeGroup()
{
    return !std::exchange(m_group, {}).empty();
}

void PanelTasks::describe(WindowContent & content) const
{
    if (!m_group.empty())
        describeGroup(content, m_group);
}

std::vector<MenuItem> PanelTasks::menuOf(Rml::Element * element)
{
    return sectionMenu(m_shared.texts, standardOrder(), m_order, m_shared.ui.sectionOfTitle(element),
        [this](SectionOrder order) { m_order = std::move(order); });
}

common::EditorSettings PanelTasks::toSave() const
{
    return {.curve_background = std::string(nameOf(m_curve.background())), .folded = m_folded, .section_order = m_order,
        .histogram_area = std::string(nameOf(m_counts.area())), .map_shown = m_map.isOn()};
}

void PanelTasks::save()
{
    const common::EditorSettings now = toSave();
    if (now != m_saved)
        m_shared.settings.change([now](common::Settings & settings) { settings.editor = now; });
    m_saved = now;
}
}
