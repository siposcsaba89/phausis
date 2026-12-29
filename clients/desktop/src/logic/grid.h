#pragma once

#include <vector>
#include <model/image.h>

namespace desktop
{
/// All sizes are pixels.
struct GridStyle
{
    float cell_width = 200.0f; /// at least, the cells of a row share what is left
    float gap = 12.0f;
    float picture_ratio = 0.7f; /// height of the picture, as a share of the width of the cell
    float text_height = 42.0f;
    bool is_nearest = false; /// the cells come as near to the width as they can, and there are at least two in a row
};

struct CellRange
{
    int first = 0;
    int last = 0; /// not included

    bool contains(int position) const { return position >= first && position < last; }
    bool operator==(const CellRange &) const = default;
};

enum class GridMove
{
    Left,
    Right,
    Up,
    Down,
    PageUp,
    PageDown,
    First,
    Last
};

/// Where the cells of a grid are that scrolls from top to bottom. The positions count the cells row by row.
struct Grid
{
    int count = 0;
    int columns = 1;
    float cell_width = 0.0f;
    float cell_height = 0.0f;
    float gap = 0.0f;

    static Grid fit(int count, float width, const GridStyle & style);
    static Grid withColumns(int count, float width, int columns, const GridStyle & style);

    int rows() const;
    float width() const;
    float height() const;
    model::Point origin(int position) const;
    CellRange between(float top, float bottom) const;
    /// The visible cells first, then the rows ahead in the direction of scrolling, then those behind, always the nearest
    /// first.
    std::vector<int> toLoad(float top, float page, bool downwards, int rows_ahead, int rows_behind) const;
    /// The smallest change of the scroll position that makes the whole cell visible.
    float topToShow(int position, float top, float page) const;
    int move(int position, GridMove move, float page) const;

    bool operator==(const Grid &) const = default;
};
}
