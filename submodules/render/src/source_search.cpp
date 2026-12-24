#include "source_search.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>
#include <CVLight/retouch.h>
#include <color/mosaic.h>
#include "spot_plan.h"

namespace render
{
namespace
{
using cvl::Retouch;
using Spot = Retouch::Spot;
using Colour = std::array<float, 4>; /// the square roots of a Bayer block, or red, green, green, blue as means

constexpr float SMALLEST_RANGE = 48.0f; /// pixels
constexpr float LARGEST_RANGE = 600.0f;
constexpr float RADII_IN_RANGE = 6.0f;
constexpr float CELLS_IN_RADIUS = 6.0f;
constexpr size_t REFINED = 6;
constexpr size_t MOST_COMPARED = 256;
constexpr float SHIFT_WEIGHT = 0.5f; /// another brightness can be corrected
constexpr float CENTRE_WEIGHT = 2.0f; /// something in the middle of the source, such as another dust spot
constexpr float DISTANCE_WEIGHT = 1e-6f;

struct Mean
{
    Colour sum{};
    Colour squares{};
    float detail = 0.0f;
    int count = 0;

    void add(const Colour & colour, float own_detail = 0.0f)
    {
        for (size_t i = 0; i < colour.size(); ++i)
        {
            sum[i] += colour[i];
            squares[i] += colour[i] * colour[i];
        }
        detail += own_detail;
        ++count;
    }
    float mean(size_t i) const { return sum[i] / float(count); }
    float variance() const
    {
        float result = 0.0f;
        for (size_t i = 0; i < sum.size(); ++i)
            result += std::max(squares[i] / float(count) - mean(i) * mean(i), 0.0f);
        return result;
    }
    float shift() const
    {
        float result = 0.0f;
        for (size_t i = 0; i < sum.size(); ++i)
            result += mean(i) * mean(i);
        return result;
    }
};

float squared(float value)
{
    return value * value;
}

Colour difference(const Colour & a, const Colour & b)
{
    return {a[0] - b[0], a[1] - b[1], a[2] - b[2], a[3] - b[3]};
}

/// The surroundings of a spot in the smallest blocks with all colours and in larger cells of them.
class Area
{
public:
    Area(const Spot & spot, model::Size photo, const color::MosaicInfo & mosaic, const ReadSamples & read) :
        m_spot(spot), m_mosaic(mosaic), m_side(color::cellSide(mosaic))
    {
        const float border = Retouch::border(spot.radius);
        m_range = std::clamp(spot.radius * RADII_IN_RANGE, SMALLEST_RANGE, LARGEST_RANGE);
        const auto first = [&](float centre) { return std::max(int32_t(std::floor((centre - m_range - border) / float(m_side))) * m_side, 0); };
        const auto blocks = [&](float centre, int32_t start, int32_t size) {
            return (std::min(int32_t(std::ceil(centre + m_range + border)), size) - start) / m_side;
        };
        m_left = first(spot.x);
        m_top = first(spot.y);
        m_columns = std::max(blocks(spot.x, m_left, photo.width), 0);
        m_rows = std::max(blocks(spot.y, m_top, photo.height), 0);
        m_cell = std::max(int32_t(std::lround(spot.radius / CELLS_IN_RADIUS / float(m_side))), 1);
        if (m_columns < 2 || m_rows < 2)
            return;
        m_samples = read({m_left, m_top, m_columns * m_side, m_rows * m_side});
        for (float & sample : m_samples)
            sample = std::sqrt(std::max(sample, 0.0f));
        makeCells();
    }

    bool isEmpty() const { return m_cells.empty(); }
    float range() const { return m_range; }
    int32_t cellSize() const { return m_cell * m_side; }
    int32_t blockSize() const { return m_side; }
    int32_t columns() const { return m_columns / m_cell; }
    int32_t rows() const { return m_rows / m_cell; }
    int32_t blockColumns() const { return m_columns; }
    int32_t blockRows() const { return m_rows; }
    const Mean & cell(int32_t column, int32_t row) const { return m_cells[size_t(row) * columns() + column]; }
    Colour block(int32_t column, int32_t row) const
    {
        const size_t width = size_t(m_columns) * m_side, first = size_t(row) * m_side * width + size_t(column) * m_side;
        if (m_mosaic.pattern == color::MosaicInfo::PATTERN_XTRANS)
            return meansAt(column * m_side, row * m_side, &m_samples[first], width);
        return {m_samples[first], m_samples[first + 1], m_samples[first + width], m_samples[first + width + 1]};
    }
    /// Of the middle of a cell or block, from the centre of the spot.
    Eigen::Vector2f away(int32_t column, int32_t row, int32_t side) const
    {
        return {float(m_left) + (float(column) + 0.5f) * float(side) - m_spot.x, float(m_top) + (float(row) + 0.5f) * float(side) - m_spot.y};
    }
private:
    Colour meansAt(int32_t x, int32_t y, const float * samples, size_t width) const
    {
        std::array<float, 3> sum{}, count{};
        for (int32_t row = 0; row < m_side; ++row)
            for (int32_t column = 0; column < m_side; ++column)
            {
                const size_t colour = size_t(color::colourAt(m_mosaic, m_left + x + column, m_top + y + row));
                sum[colour] += samples[size_t(row) * width + column];
                ++count[colour];
            }
        const float green = sum[1] / count[1];
        return {sum[0] / count[0], green, green, sum[2] / count[2]};
    }
    void makeCells()
    {
        m_cells.resize(size_t(columns()) * rows());
        for (int32_t row = 0; row < rows() * m_cell; ++row)
            for (int32_t column = 0; column < columns() * m_cell; ++column)
            {
                const Colour colour = block(column, row);
                const Colour right = difference(colour, block(std::min(column + 1, m_columns - 1), row));
                const Colour below = difference(colour, block(column, std::min(row + 1, m_rows - 1)));
                float detail = 0.0f;
                for (size_t i = 0; i < colour.size(); ++i)
                    detail += squared(right[i]) + squared(below[i]);
                m_cells[size_t(row / m_cell) * columns() + column / m_cell].add(colour, detail);
            }
    }

    Spot m_spot;
    color::MosaicInfo m_mosaic;
    int32_t m_side; /// of a block, in pixels
    float m_range = 0.0f;
    int32_t m_left = 0, m_top = 0;
    int32_t m_columns = 0, m_rows = 0; /// blocks
    int32_t m_cell = 1; /// blocks on each side
    std::vector<float> m_samples;
    std::vector<Mean> m_cells;
};

struct Cell
{
    int32_t column = 0;
    int32_t row = 0;
};

struct Candidate
{
    int32_t across = 0; /// pixels
    int32_t down = 0;
    float compared = 0.0f; /// how different the surroundings are
    float rest = 0.0f; /// what else is against it
};

class Search
{
public:
    Search(const Area & area, const Spot & spot, model::Size photo, std::vector<Spot> others) :
        m_area(area), m_spot(spot), m_photo(photo), m_others(std::move(others))
    {
        const float inner = Retouch::reach(spot.radius), outer = Retouch::border(spot.radius);
        for (int32_t row = 0; row < area.rows(); ++row)
            for (int32_t column = 0; column < area.columns(); ++column)
            {
                const Eigen::Vector2f away = area.away(column, row, area.cellSize());
                const float distance = away.norm();
                if (distance < inner)
                    m_inside.push_back({column, row});
                else if (distance < outer && isClean(away))
                    m_ring.push_back({column, row});
            }
        for (int32_t row = 0; row < area.blockRows(); ++row)
            for (int32_t column = 0; column < area.blockColumns(); ++column)
            {
                const Eigen::Vector2f away = area.away(column, row, area.blockSize());
                if (away.norm() >= inner && away.norm() < outer && isClean(away))
                    m_blocks.push_back({column, row});
            }
        const size_t step = m_blocks.size() / MOST_COMPARED + 1;
        for (size_t i = 0; i * step < m_blocks.size(); ++i)
            m_blocks[i] = m_blocks[i * step];
        m_blocks.resize((m_blocks.size() + step - 1) / step);
        for (const Cell & cell : m_ring)
            addCell(m_around, cell);
    }

    std::optional<Candidate> run() const
    {
        std::vector<Candidate> found;
        const int32_t side = m_area.cellSize(), steps = int32_t(m_area.range()) / side;
        for (int32_t down = -steps; down <= steps; ++down)
            for (int32_t across = -steps; across <= steps; ++across)
                if (const auto candidate = compareCells(across, down))
                    found.push_back(*candidate);
        if (found.empty())
            return std::nullopt;
        std::ranges::stable_sort(found, {}, &Candidate::compared);
        found.resize(std::min(found.size(), REFINED));
        if (side <= m_area.blockSize() || m_blocks.empty())
            return found.front();
        std::optional<Candidate> best;
        for (const Candidate & rough : found)
            refine(rough, best);
        return best ? best : found.front();
    }
private:
    bool isClean(const Eigen::Vector2f & away) const
    {
        return std::ranges::none_of(m_others, [&](const Spot & other) {
            return std::hypot(m_spot.x + away.x() - other.x, m_spot.y + away.y() - other.y) < Retouch::reach(other.radius);
        });
    }

    bool isAllowed(int32_t across, int32_t down) const
    {
        const float reach = Retouch::reach(m_spot.radius), distance = std::hypot(float(across), float(down));
        const float x = m_spot.x + float(across), y = m_spot.y + float(down);
        return distance >= 2.0f * reach && distance <= m_area.range() && x >= reach && y >= reach &&
            x + reach <= float(m_photo.width) && y + reach <= float(m_photo.height) && std::ranges::none_of(m_others, [&](const Spot & other) {
            return std::hypot(x - other.x, y - other.y) < reach + Retouch::reach(other.radius);
        });
    }

    void addCell(Mean & sum, const Cell & cell) const
    {
        const Mean & found = m_area.cell(cell.column, cell.row);
        sum.add({found.mean(0), found.mean(1), found.mean(2), found.mean(3)}, found.detail / float(found.count));
    }

    std::optional<Candidate> compareCells(int32_t across, int32_t down) const
    {
        Candidate candidate{across * m_area.cellSize(), down * m_area.cellSize()};
        if (!isAllowed(candidate.across, candidate.down))
            return std::nullopt;
        const auto moved = [&](const Cell & cell) { return Cell{cell.column + across, cell.row + down}; };
        const auto exists = [&](const Cell & cell) {
            return cell.column >= 0 && cell.row >= 0 && cell.column < m_area.columns() && cell.row < m_area.rows();
        };
        Mean difference_around, around, inside;
        for (const Cell & cell : m_ring)
        {
            const Cell source = moved(cell);
            if (!exists(source))
                return std::nullopt;
            const Mean & here = m_area.cell(cell.column, cell.row), & there = m_area.cell(source.column, source.row);
            difference_around.add({here.mean(0) - there.mean(0), here.mean(1) - there.mean(1), here.mean(2) - there.mean(2),
                here.mean(3) - there.mean(3)});
            addCell(around, source);
        }
        for (const Cell & cell : m_inside)
        {
            if (!exists(moved(cell)))
                return std::nullopt;
            addCell(inside, moved(cell));
        }
        if (around.count > 0 && inside.count > 0)
        {
            float middle = 0.0f;
            for (size_t i = 0; i < around.sum.size(); ++i)
                middle += squared(inside.mean(i) - around.mean(i));
            const float detail = (inside.detail + around.detail) / float(inside.count + around.count);
            candidate.rest = CENTRE_WEIGHT * middle + std::max(inside.variance() - m_around.variance(), 0.0f) +
                squared(std::sqrt(detail) - std::sqrt(m_around.detail / float(m_around.count)));
            candidate.compared = difference_around.variance() + SHIFT_WEIGHT * difference_around.shift();
        }
        candidate.rest += DISTANCE_WEIGHT * squared(std::hypot(float(candidate.across), float(candidate.down)) / m_area.range());
        candidate.compared += candidate.rest;
        return candidate;
    }

    void refine(const Candidate & rough, std::optional<Candidate> & best) const
    {
        const int32_t step = m_area.blockSize(), steps = (m_area.cellSize() + 2 * step - 1) / (2 * step) * step;
        for (int32_t down = rough.down - steps; down <= rough.down + steps; down += step)
            for (int32_t across = rough.across - steps; across <= rough.across + steps; across += step)
            {
                if (!isAllowed(across, down))
                    continue;
                Mean around;
                for (const Cell & block : m_blocks)
                {
                    const Cell source{block.column + across / step, block.row + down / step};
                    if (source.column < 0 || source.row < 0 || source.column >= m_area.blockColumns() || source.row >= m_area.blockRows())
                        break;
                    around.add(difference(m_area.block(block.column, block.row), m_area.block(source.column, source.row)));
                }
                if (around.count < int(m_blocks.size()))
                    continue;
                const float compared = around.variance() + SHIFT_WEIGHT * around.shift() + rough.rest;
                if (!best || compared < best->compared)
                    best = {across, down, compared, rough.rest};
            }
    }

    const Area & m_area;
    Spot m_spot;
    model::Size m_photo;
    std::vector<Spot> m_others;
    std::vector<Cell> m_ring, m_inside, m_blocks;
    Mean m_around;
};
}

model::Point findSource(const model::Spots & spots, size_t index, model::Size photo, const color::MosaicInfo & mosaic,
    const ReadSamples & read)
{
    const Spot spot = placeSpot(spots[index], photo);
    std::vector<Spot> others;
    for (size_t i = 0; i < spots.size(); ++i)
        if (i != index)
            others.push_back(placeSpot(spots[i], photo));
    const Area area(spot, photo, mosaic, read);
    std::optional<Candidate> found;
    if (!area.isEmpty())
    {
        found = Search(area, spot, photo, others).run();
        if (!found)
            found = Search(area, spot, photo, {}).run();
    }
    if (!found)
    {
        const int32_t distance = int32_t(std::ceil(2.0f * Retouch::reach(spot.radius)));
        found = Candidate{spot.x < float(photo.width) * 0.5f ? distance : -distance, 0};
    }
    return {std::clamp((spot.x + float(found->across)) / float(photo.width), 0.0f, 1.0f),
        std::clamp((spot.y + float(found->down)) / float(photo.height), 0.0f, 1.0f)};
}
}
