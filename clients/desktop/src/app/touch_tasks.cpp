#include <app/touch_tasks.h>

#include <utility>

namespace desktop
{
namespace
{
constexpr int HOLDS[] = {0, 100, 200, 300, 400, 500};

std::string holdText(const Texts & texts, int milliseconds)
{
    if (milliseconds == 0)
        return texts("slider_hold.at_once");
    return texts("format.seconds", {{"number", texts.number(milliseconds / 1000.0, 1)}});
}
}

TouchTasks::TouchTasks(const Shared & shared, std::function<bool()> is_for_fingers) :
    m_shared(shared), m_is_for_fingers(std::move(is_for_fingers))
{
}

std::vector<DialogField> TouchTasks::settings(const Texts & texts)
{
    if (!m_is_for_fingers())
        return {};
    return {{.label = texts("slider_hold.title"),
        .note = texts("slider_hold.note"),
        .choice = holdText(texts, m_shared.settings.now().slider_hold),
        .list = [this] { return holds(); }}};
}

std::vector<MenuItem> TouchTasks::holds() const
{
    std::vector<MenuItem> items;
    for (const int hold : HOLDS)
        items.push_back({.label = holdText(m_shared.texts, hold),
            .action = [this, hold] {
                m_shared.settings.change([hold](common::Settings & settings) { settings.slider_hold = hold; });
                m_shared.redraw();
            },
            .is_chosen = hold == m_shared.settings.now().slider_hold});
    return items;
}
}
