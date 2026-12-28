#pragma once

#include <algorithm>
#include <format>
#include <string>
#include <vector>
#include "core/import_places.h"

namespace core
{
inline void makeNamesDifferent(std::vector<ImportPlace> & places)
{
    for (auto place = places.begin(); place != places.end(); ++place)
    {
        const std::string name = place->name;
        for (int number = 2; std::ranges::contains(places.begin(), place, place->name, &ImportPlace::name); ++number)
            place->name = std::format("{} ({})", name, number);
    }
}
}
