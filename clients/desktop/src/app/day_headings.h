#pragma once

#include <functional>
#include <optional>
#include <vector>
#include <RmlUi/Core/Element.h>
#include <logic/grid_sections.h>
#include <logic/photo_days.h>
#include <logic/texts.h>

namespace desktop
{
/// The headings above the photos of each day in the grid of the gallery. It has elements only for the visible ones.
class DayHeadings
{
public:
    static constexpr float HEIGHT = 34.0f; /// at 100 %

    explicit DayHeadings(const Texts & texts) : m_texts(texts) {}

    /// Takes the first child of the element as the pattern.
    void attach(Rml::Element & content);
    void detach();
    /// The days begin at a position of the grid. The rest is pixels, and from top to bottom is visible.
    void show(const std::vector<PhotoDay> & days, const GridSections & grid, int first_position, float height, float top, float bottom);
    /// For days that stand next to each other: each heading is as wide as its photos, and tells whether all of them are chosen.
    void useOwnWidths(std::function<bool(const PhotoDay &)> is_chosen) { m_is_chosen = std::move(is_chosen); }
    /// Null when the element is no heading.
    const PhotoDay * dayOf(const Rml::Element * element) const;
    Rml::Element * elementOf(const PhotoDay & day) const;
private:
    struct Heading
    {
        Rml::Element * root = nullptr;
        std::optional<PhotoDay> day;
        float top = -1.0f;
        float height = 0.0f;
        float left = -1.0f;
        float width = 0.0f;
    };

    void refresh(Heading & heading, const PhotoDay & day, float top, float height);
    void hide(Heading & heading);

    const Texts & m_texts;
    std::function<bool(const PhotoDay &)> m_is_chosen;
    Rml::Element * m_content = nullptr;
    Rml::ElementPtr m_pattern;
    std::vector<Heading> m_headings; /// a day has the one at its index, modulo their number
};
}
