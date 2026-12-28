#include <app/day_headings.h>

#include <algorithm>
#include <utility>
#include <RmlUi/Core/StringUtilities.h>

namespace desktop
{
void DayHeadings::attach(Rml::Element & content)
{
    m_content = &content;
    m_pattern = content.RemoveChild(content.GetFirstChild());
}

void DayHeadings::detach()
{
    for (const Heading & heading : m_headings)
        m_content->RemoveChild(heading.root);
    m_headings.clear();
}

void DayHeadings::show(const std::vector<PhotoDay> & days, const GridSections & grid, int first_position, float height, float top,
    float bottom)
{
    const auto topOf = [&](const PhotoDay & day) { return grid.origin(first_position + day.first).y - height; };
    const auto first = std::ranges::upper_bound(days, top - height, {}, topOf);
    const auto last = std::ranges::lower_bound(first, days.end(), bottom, {}, topOf);
    const size_t start = size_t(first - days.begin()), count = size_t(last - first);
    while (m_headings.size() < count)
        m_headings.push_back({m_content->AppendChild(m_pattern->Clone())});
    for (size_t i = start; i < start + m_headings.size(); ++i)
        if (Heading & heading = m_headings[i % m_headings.size()]; i < start + count)
            refresh(heading, days[i], topOf(days[i]), height);
        else
            hide(heading);
}

void DayHeadings::refresh(Heading & heading, const PhotoDay & day, float top, float height)
{
    if (std::exchange(heading.top, top) != top)
        heading.root->SetProperty(Rml::PropertyId::Top, Rml::Property(top, Rml::Unit::PX));
    if (std::exchange(heading.height, height) != height)
        heading.root->SetProperty(Rml::PropertyId::Height, Rml::Property(height, Rml::Unit::PX));
    if (heading.day == day)
        return;
    if (!heading.day)
        heading.root->SetProperty(Rml::PropertyId::Visibility, Rml::Property(Rml::Style::Visibility::Visible));
    const auto write = [&](const char * selector, const std::string & text) {
        heading.root->QuerySelector(selector)->SetInnerRML(Rml::StringUtilities::EncodeRml(text));
    };
    write(".date", dayTitle(m_texts, day.day));
    write(".count", m_texts.counted("gallery.count", uint64_t(day.count + day.hidden)));
    write(".text", day.folder);
    heading.root->SetClass("with-folder", !day.folder.empty());
    heading.day = day;
}

void DayHeadings::hide(Heading & heading)
{
    if (!heading.day)
        return;
    heading.day.reset();
    heading.root->SetProperty(Rml::PropertyId::Visibility, Rml::Property(Rml::Style::Visibility::Hidden));
}

const PhotoDay * DayHeadings::dayOf(const Rml::Element * element) const
{
    const auto heading = std::ranges::find(m_headings, element, &Heading::root);
    return heading != m_headings.end() && heading->day ? &*heading->day : nullptr;
}

Rml::Element * DayHeadings::elementOf(const PhotoDay & day) const
{
    const auto heading = std::ranges::find(m_headings, std::optional(day), &Heading::day);
    return heading != m_headings.end() ? heading->root : nullptr;
}
}
