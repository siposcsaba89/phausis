#include "logic/grid_sections.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <ranges>

namespace desktop
{
std::vector<GridBlock> denseBlocks(const std::vector<GridStretch> & stretches, float width, const GridStyle & style, float day_heading,
    const GridFrame & frame)
{
    const Grid full = Grid::fit(0, width, style);
    std::vector<GridBlock> blocks;
    int used = 0; /// columns of the last row, when more days can follow in it
    for (size_t i = 0; i < stretches.size(); ++i)
    {
        const GridStretch & stretch = stretches[i];
        const float heading = stretch.starts_day ? day_heading : 0.0f;
        const bool is_whole_day = stretch.starts_day && (i + 1 == stretches.size() || stretches[i + 1].starts_day);
        if (stretch.is_framed)
        {
            GridBlock block(Grid::withColumns(stretch.count, width - 2.0f * frame.margin, full.columns, style), heading + frame.head);
            block.left = block.footer = frame.margin;
            blocks.push_back(block);
            used = 0;
        }
        else if (is_whole_day && stretch.count < full.columns)
        {
            Grid grid = full;
            grid.count = grid.columns = stretch.count;
            GridBlock block(grid, heading);
            block.is_beside = used > 0 && used + stretch.count <= full.columns;
            used = block.is_beside ? used : 0;
            block.left = float(used) * (full.cell_width + full.gap);
            used += stretch.count;
            blocks.push_back(block);
        }
        else
        {
            Grid grid = full;
            grid.count = stretch.count;
            blocks.push_back({grid, heading});
            used = 0;
        }
    }
    return blocks;
}

GridSections::GridSections(const std::vector<GridBlock> & blocks, float gap)
{
    m_sections.reserve(blocks.size());
    for (const GridBlock & block : blocks)
    {
        const Grid & grid = block.grid;
        const float heading = block.heading;
        if (grid.count == 0)
            continue;
        Section section{.grid = grid, .top = heading, .heading = heading, .left = block.left, .footer = block.footer};
        if (!m_sections.empty())
        {
            const Section & above = m_sections.back();
            section.first = above.first + above.grid.count;
            section.first_row = above.first_row + (block.is_beside ? 0 : above.grid.rows());
            section.top = block.is_beside ? above.top : above.top + above.grid.height() + above.footer + gap + heading;
        }
        m_sections.push_back(section);
    }
}

int GridSections::count() const
{
    return m_sections.empty() ? 0 : m_sections.back().first + m_sections.back().grid.count;
}

float GridSections::height() const
{
    return m_sections.empty() ? 0.0f : m_sections.back().top + m_sections.back().grid.height() + m_sections.back().footer;
}

const GridSections::Section & GridSections::sectionOf(int position) const
{
    return *std::prev(std::ranges::upper_bound(m_sections | std::views::drop(1), position, {}, &Section::first));
}

const Grid & GridSections::gridOf(int position) const
{
    return sectionOf(position).grid;
}

model::Point GridSections::origin(int position) const
{
    const Section & section = sectionOf(position);
    const model::Point origin = section.grid.origin(position - section.first);
    return {section.left + origin.x, section.top + origin.y};
}

float GridSections::topOf(int position) const
{
    const Section & section = sectionOf(position);
    return section.top - section.heading;
}

float GridSections::leftOf(int position) const
{
    const Section & section = sectionOf(position);
    return section.left - section.footer;
}

float GridSections::widthOf(int position) const
{
    const Section & section = sectionOf(position);
    return section.grid.width() + 2.0f * section.footer;
}

CellRange GridSections::between(float top, float bottom) const
{
    CellRange range;
    for (const Section & section : m_sections)
    {
        const CellRange cells = section.grid.between(top - section.top, bottom - section.top);
        if (cells.first == cells.last)
            continue;
        if (range.first == range.last)
            range.first = section.first + cells.first;
        range.last = section.first + cells.last;
    }
    return range;
}

std::vector<int> GridSections::touchedBy(model::Point corner, model::Point other) const
{
    const auto [left, right] = std::minmax(corner.x, other.x);
    const auto [top, bottom] = std::minmax(corner.y, other.y);
    std::vector<int> touched;
    const CellRange cells = between(top, std::max(bottom, top + 1.0f));
    for (int i = cells.first; i < cells.last; ++i)
        if (const float start = origin(i).x; start < std::max(right, left + 1.0f) && start + gridOf(i).cell_width > left)
            touched.push_back(i);
    return touched;
}

int GridSections::rowOf(int position) const
{
    const Section & section = sectionOf(position);
    return section.first_row + (position - section.first) / section.grid.columns;
}

CellRange GridSections::cellsOf(int row) const
{
    if (m_sections.empty() || row < 0 || row >= m_sections.back().first_row + m_sections.back().grid.rows())
        return {};
    const Section & section = *std::prev(std::ranges::upper_bound(m_sections | std::views::drop(1), row, {}, &Section::first_row));
    if (const Section & leftmost = *std::ranges::lower_bound(m_sections, section.first_row, {}, &Section::first_row); &leftmost != &section)
        return {leftmost.first, section.first + section.grid.count};
    const int first = (row - section.first_row) * section.grid.columns;
    return {section.first + first, section.first + std::min(first + section.grid.columns, section.grid.count)};
}

std::vector<int> GridSections::toLoad(float top, float page, bool downwards, int rows_ahead, int rows_behind) const
{
    std::vector<int> result;
    const CellRange visible = between(top, top + page);
    if (visible.first == visible.last)
        return result;
    const auto add_row = [&](int row) {
        const CellRange cells = cellsOf(row);
        for (int i = cells.first; i < cells.last; ++i)
            result.push_back(i);
    };
    const int first_row = rowOf(visible.first), last_row = rowOf(visible.last - 1);
    for (int row = first_row; row <= last_row; ++row)
        add_row(row);
    for (const bool below : {downwards, !downwards})
        for (int i = 1; i <= (below == downwards ? rows_ahead : rows_behind); ++i)
            add_row(below ? last_row + i : first_row - i);
    return result;
}

float GridSections::topToShow(int position, float top, float page) const
{
    const Section & section = sectionOf(position);
    const float cell = section.top + section.grid.topToShow(position - section.first, top - section.top, page);
    const float with_heading = std::min(cell, section.top - section.heading);
    const bool has_room = with_heading + page >= section.top + section.grid.cell_height;
    return position - section.first < section.grid.columns && has_room ? with_heading : cell;
}

int GridSections::nearest(int row, float middle) const
{
    const CellRange cells = cellsOf(row);
    int best = cells.first;
    const auto distance = [&](int position) {
        return std::abs(origin(position).x + gridOf(position).cell_width * 0.5f - middle);
    };
    for (int i = cells.first; i < cells.last; ++i)
        if (distance(i) < distance(best))
            best = i;
    return best;
}

int GridSections::move(int position, GridMove move, float page) const
{
    if (m_sections.empty())
        return -1;
    const int last = count() - 1;
    if (move == GridMove::First || move == GridMove::Last)
        return move == GridMove::First ? 0 : last;
    if (position < 0)
        return 0;
    if (move == GridMove::Left || move == GridMove::Right)
        return std::clamp(position + (move == GridMove::Right ? 1 : -1), 0, last);

    const bool downwards = move == GridMove::Down || move == GridMove::PageDown;
    const Section & section = sectionOf(position);
    const int row = rowOf(position);
    const int edge_row = downwards ? section.first_row + section.grid.rows() - 1 : section.first_row;
    const int edge_position = downwards ? last : 0;
    const float middle = origin(position).x + section.grid.cell_width * 0.5f;
    const int inside = section.first + section.grid.move(position - section.first, move, page);
    if (&section == &sectionOf(edge_position))
        return inside;
    if (move == GridMove::Up || move == GridMove::Down)
    {
        const int next = row + (downwards ? 1 : -1);
        return row != edge_row ? inside : next < 0 || next > rowOf(last) ? position : nearest(next, middle);
    }

    const float top = origin(position).y;
    int target = row;
    for (int next = row + (downwards ? 1 : -1); next >= 0 && next <= rowOf(last); next += downwards ? 1 : -1)
    {
        if (next != row + (downwards ? 1 : -1) && std::abs(origin(cellsOf(next).first).y - top) > page + section.grid.gap)
            break;
        target = next;
    }
    return nearest(target, middle);
}
}
