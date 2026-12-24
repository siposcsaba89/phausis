#include "plane.h"

#include <algorithm>
#include <cmath>

namespace lookfit
{
float Plane::at(double x, double y) const
{
    const float px = float(std::clamp(x, 0.0, double(size.width - 1)));
    const float py = float(std::clamp(y, 0.0, double(size.height - 1)));
    const int left = std::min(int(px), std::max(size.width - 2, 0)), top = std::min(int(py), std::max(size.height - 2, 0));
    const int right = std::min(left + 1, size.width - 1), bottom = std::min(top + 1, size.height - 1);
    const float fx = px - float(left), fy = py - float(top);
    const float * upper = row(top);
    const float * lower = row(bottom);
    return (upper[left] * (1.0f - fx) + upper[right] * fx) * (1.0f - fy) + (lower[left] * (1.0f - fx) + lower[right] * fx) * fy;
}

RowReducer::RowReducer(model::Size source, model::Size target) :
    m_source(source), m_result(target), m_line(size_t(target.width))
{
}

void RowReducer::add(const float * row)
{
    const double step = double(m_source.width) / m_result.size.width;
    for (int x = 0; x < m_result.size.width; ++x)
    {
        const double begin = x * step, end = std::min((x + 1) * step, double(m_source.width));
        const int first = int(begin), last = std::max(first, int(std::ceil(end)) - 1);
        double sum = row[first] * (std::min(first + 1.0, end) - begin);
        for (int i = first + 1; i < last; ++i)
            sum += row[i];
        if (last > first)
            sum += row[last] * (end - last);
        m_line[x] = float(sum / step);
    }
    const double scale = double(m_result.size.height) / m_source.height;
    const double begin = m_row * scale, end = (m_row + 1) * scale;
    ++m_row;
    for (int y = int(begin); y < std::min(int(std::ceil(end)), m_result.size.height); ++y)
    {
        const float weight = float(std::min(end, y + 1.0) - std::max(begin, double(y)));
        float * target = m_result.row(y);
        for (int x = 0; x < m_result.size.width; ++x)
            target[x] += weight * m_line[x];
    }
}

Plane reduce(const Plane & plane, model::Size target)
{
    RowReducer reducer(plane.size, target);
    for (int y = 0; y < plane.size.height; ++y)
        reducer.add(plane.row(y));
    return reducer.take();
}

Plane turned(const Plane & plane, int quarter_turns)
{
    const int turns = quarter_turns & 3;
    if (turns == 0)
        return plane;
    const auto [width, height] = plane.size;
    Plane result(turns == 2 ? plane.size : model::Size{height, width});
    for (int y = 0; y < result.size.height; ++y)
        for (int x = 0; x < result.size.width; ++x)
            result.row(y)[x] = turns == 1 ? plane.row(x)[width - 1 - y] :
                turns == 2 ? plane.row(height - 1 - y)[width - 1 - x] : plane.row(height - 1 - x)[y];
    return result;
}

Plane blurred(const Plane & plane, double sigma)
{
    const int radius = int(4.0 * sigma + 0.5);
    std::vector<float> weights(radius + 1);
    double sum = 0.0;
    for (int i = 0; i <= radius; ++i)
    {
        weights[i] = float(std::exp(-0.5 * i * i / (sigma * sigma)));
        sum += (i == 0 ? 1.0 : 2.0) * weights[i];
    }
    for (float & weight : weights)
        weight = float(weight / sum);

    const auto [width, height] = plane.size;
    Plane result(plane.size);
    std::vector<float> line(size_t(width) + 2 * radius);
    for (int y = 0; y < height; ++y)
    {
        float * middle = line.data() + radius;
        std::fill(line.begin(), line.end(), 0.0f);
        for (int i = 0; i <= radius; ++i)
        {
            const float * above = plane.row(std::max(y - i, 0));
            const float * below = plane.row(std::min(y + i, height - 1));
            const float weight = i == 0 ? weights[0] / 2.0f : weights[i];
            for (int x = 0; x < width; ++x)
                middle[x] += weight * (above[x] + below[x]);
        }
        std::fill_n(line.begin(), radius, middle[0]);
        std::fill_n(middle + width, radius, middle[width - 1]);
        float * target = result.row(y);
        for (int x = 0; x < width; ++x)
            target[x] = weights[0] * middle[x];
        for (int i = 1; i <= radius; ++i)
            for (int x = 0; x < width; ++x)
                target[x] += weights[i] * (middle[x - i] + middle[x + i]);
    }
    return result;
}

Plane halved(const Plane & plane)
{
    Plane result({plane.size.width / 2, plane.size.height / 2});
    for (int y = 0; y < result.size.height; ++y)
    {
        const float * upper = plane.row(y * 2);
        const float * lower = plane.row(y * 2 + 1);
        for (int x = 0; x < result.size.width; ++x)
            result.row(y)[x] = 0.25f * (upper[x * 2] + upper[x * 2 + 1] + lower[x * 2] + lower[x * 2 + 1]);
    }
    return result;
}

Plane luminance(std::span<const Plane, 3> rgb)
{
    Plane result(rgb[0].size);
    for (size_t i = 0; i < result.values.size(); ++i)
        result.values[i] = 0.25f * rgb[0].values[i] + 0.5f * rgb[1].values[i] + 0.25f * rgb[2].values[i];
    return result;
}
}
