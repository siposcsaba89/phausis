#pragma once

#include <cstddef>
#include <vector>
#include <model/image.h>
#include "logic/grid.h"

namespace desktop
{
/// A grid with room for a heading above it.
struct GridBlock
{
    GridBlock(const Grid & grid, float heading = 0.0f) : grid(grid), heading(heading) {}

    Grid grid;
    float heading = 0.0f;
    float left = 0.0f;
    float footer = 0.0f;
    bool is_beside = false; /// in the same row as the one before it. Both have only one row
};

/// Photos of the gallery that follow each other.
struct GridStretch
{
    int count = 0;
    bool starts_day = false;
    bool is_framed = false; /// an open group
};

struct GridFrame
{
    float head = 0.0f;
    float margin = 0.0f;
};

/// Small days stand next to each other in one row, and an open group has a frame around it.
std::vector<GridBlock> denseBlocks(const std::vector<GridStretch> & stretches, float width, const GridStyle & style, float day_heading,
    const GridFrame & frame);

/// Several grids one below the other that scroll as one. The positions count the cells of all grids from top to bottom.
class GridSections
{
public:
    GridSections() = default;
    /// A grid without cells takes no space.
    GridSections(const std::vector<GridBlock> & blocks, float gap);

    int count() const;
    float height() const;
    const Grid & gridOf(int position) const;
    model::Point origin(int position) const;
    /// Of the heading above the block of this cell.
    float topOf(int position) const;
    float leftOf(int position) const;
    float widthOf(int position) const;
    /// These four are like those of a grid. For a cell of the first row the heading becomes visible too.
    CellRange between(float top, float bottom) const;
    std::vector<int> touchedBy(model::Point corner, model::Point other) const;
    std::vector<int> toLoad(float top, float page, bool downwards, int rows_ahead, int rows_behind) const;
    float topToShow(int position, float top, float page) const;
    int move(int position, GridMove move, float page) const;

    bool operator==(const GridSections &) const = default;
private:
    struct Section
    {
        Grid grid;
        int first = 0;
        int first_row = 0;
        float top = 0.0f; /// of the grid, below the heading
        float heading = 0.0f;
        float left = 0.0f;
        float footer = 0.0f;

        bool operator==(const Section &) const = default;
    };

    const Section & sectionOf(int position) const;
    int rowOf(int position) const;
    CellRange cellsOf(int row) const;
    /// The cell of a row that is nearest to this place from left to right.
    int nearest(int row, float middle) const;

    std::vector<Section> m_sections;
};
}
