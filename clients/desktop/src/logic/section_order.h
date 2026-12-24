#pragma once

#include <functional>
#include <string>
#include <string_view>
#include <vector>
#include "logic/dialog_content.h"

namespace desktop
{
/// The sections of the panel by their ids. The first and the last one stay in their places.
using SectionOrder = std::vector<std::string>;

/// The saved order without unknown ids. A section that is missing in it comes behind the one before it in the standard order.
SectionOrder arrangeSections(const SectionOrder & standard, const SectionOrder & saved);

/// Empty for a section that cannot be moved. The function gets the order to save, which is empty for the standard one.
std::vector<MenuItem> sectionMenu(const Texts & texts, const SectionOrder & standard, const SectionOrder & saved,
    std::string_view id, std::function<void(SectionOrder)> save);
}
