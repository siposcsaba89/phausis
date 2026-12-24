#include "logic/section_order.h"

#include <algorithm>
#include <utility>

namespace desktop
{
SectionOrder arrangeSections(const SectionOrder & standard, const SectionOrder & saved)
{
    SectionOrder order{standard.front()};
    const auto add = [&](SectionOrder::const_iterator place, const std::string & id) {
        if (id != standard.back() && !std::ranges::contains(order, id))
            order.insert(place, id);
    };
    for (const std::string & id : saved)
        if (std::ranges::contains(standard, id))
            add(order.end(), id);
    for (size_t i = 1; i < standard.size(); ++i)
        add(std::ranges::find(order, standard[i - 1]) + 1, standard[i]);
    order.push_back(standard.back());
    return order;
}

std::vector<MenuItem> sectionMenu(const Texts & texts, const SectionOrder & standard, const SectionOrder & saved,
    std::string_view id, std::function<void(SectionOrder)> save)
{
    const SectionOrder order = arrangeSections(standard, saved);
    const size_t place = size_t(std::ranges::find(order, id) - order.begin());
    if (place == 0 || place + 1 >= order.size())
        return {};
    const auto swapped = [&](size_t upper) {
        return [save, order, upper] {
            SectionOrder moved = order;
            std::swap(moved[upper], moved[upper + 1]);
            save(std::move(moved));
        };
    };
    return {{.label = texts("menu.move_up"), .action = swapped(place - 1), .is_enabled = place > 1},
        {.label = texts("menu.move_down"), .action = swapped(place), .is_enabled = place + 2 < order.size()},
        {.label = texts("menu.original_order"), .action = [save] { save({}); }, .starts_group = true,
            .is_enabled = order != standard}};
}
}
