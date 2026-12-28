#pragma once

#include <ranges>
#include <utility>
#include <vector>

namespace model
{
/// As std::vector::append_range, which the standard library of GCC 14 does not have.
template <typename T, std::ranges::input_range Range>
void append(std::vector<T> & to, Range && range)
{
    for (auto && element : range)
        to.emplace_back(std::forward<decltype(element)>(element));
}
}
