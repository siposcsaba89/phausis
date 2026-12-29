#include "logic/grid.h"

#include <algorithm>
#include <cmath>

namespace desktop
{
Grid Grid::fit(int count, float width, const GridStyle & style)
{
    const float columns = (width + style.gap) / (style.cell_width + style.gap);
    return withColumns(count, width, style.is_nearest ? std::max(2, int(std::lround(columns))) : std::max(1, int(columns)), style);
}

Grid Grid::withColumns(int count, float width, int columns, const GridStyle & style)
{
    Grid grid{.count = count, .columns = columns, .gap = style.gap};
    grid.cell_width = std::max(1.0f, std::floor((width + style.gap) / float(grid.columns)) - style.gap);
    grid.cell_height = std::round(grid.cell_width * style.picture_ratio + style.text_height);
    return grid;
}

int Grid::rows() const
{
    return (count + columns - 1) / columns;
}

float Grid::width() const
{
    return std::max(0.0f, float(columns) * (cell_width + gap) - gap);
}

float Grid::height() const
{
    return std::max(0.0f, float(rows()) * (cell_height + gap) - gap);
}

model::Point Grid::origin(int position) const
{
    return {float(position % columns) * (cell_width + gap), float(position / columns) * (cell_height + gap)};
}

CellRange Grid::between(float top, float bottom) const
{
    if (count == 0 || bottom <= top || cell_height <= 0.0f)
        return {};
    const float pitch = cell_height + gap;
    const int first_row = std::clamp(int(std::floor((top + gap) / pitch)), 0, rows());
    const int last_row = std::clamp(int(std::ceil(bottom / pitch)), first_row, rows());
    return {std::min(first_row * columns, count), std::min(last_row * columns, count)};
}

std::vector<int> Grid::toLoad(float top, float page, bool downwards, int rows_ahead, int rows_behind) const
{
    const CellRange visible = between(top, top + page);
    std::vector<int> result;
    const auto add_row = [&](int row) {
        for (int i = std::max(0, row * columns); i < std::min(count, (row + 1) * columns); ++i)
            result.push_back(i);
    };
    if (visible.first == visible.last)
        return result;
    const int first_row = visible.first / columns;
    const int last_row = (visible.last - 1) / columns;
    for (int row = first_row; row <= last_row; ++row)
        add_row(row);
    for (const bool below : {downwards, !downwards})
        for (int i = 1; i <= (below == downwards ? rows_ahead : rows_behind); ++i)
            add_row(below ? last_row + i : first_row - i);
    return result;
}

float Grid::topToShow(int position, float top, float page) const
{
    const float start = origin(position).y;
    if (start < top || cell_height > page)
        return start;
    return std::max(top, start + cell_height - page);
}

int Grid::move(int position, GridMove move, float page) const
{
    if (count == 0)
        return -1;
    if (position < 0)
        return move == GridMove::Last ? count - 1 : 0;
    const int page_rows = std::max(1, int((page + gap) / (cell_height + gap)));
    const auto down = [&](int steps) {
        const int row = std::min(position / columns + steps, rows() - 1);
        return std::min(row * columns + position % columns, count - 1);
    };
    const auto up = [&](int steps) {
        return std::max(position / columns - steps, 0) * columns + position % columns;
    };
    switch (move)
    {
    case GridMove::Left: return std::max(position - 1, 0);
    case GridMove::Right: return std::min(position + 1, count - 1);
    case GridMove::Up: return up(1);
    case GridMove::Down: return down(1);
    case GridMove::PageUp: return up(page_rows);
    case GridMove::PageDown: return down(page_rows);
    case GridMove::First: return 0;
    case GridMove::Last: return count - 1;
    }
    return position;
}
}
