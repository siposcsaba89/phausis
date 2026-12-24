#include "photo_planes.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include <color/srgb.h>

namespace lookfit
{
namespace
{
const int COMPARED_WIDTH = 1600;
const float MAX_LUMINANCE = 4.0f * 255.0f;

std::array<float, 256> linearTable(model::PreviewColours colours)
{
    std::array<float, 256> table;
    for (int i = 0; i < 256; ++i)
        table[i] = colours == model::PreviewColours::Srgb ? color::srgbDecode(i / 255.0f) : std::pow(i / 255.0f, 563.0f / 256.0f);
    return table;
}

void adobeToSrgb(std::array<Plane, 3> & planes)
{
    Eigen::Matrix3f to_srgb;
    to_srgb << 1.3982833f, -0.3982833f, 0.0f,
               0.0f, 1.0f, 0.0f,
               0.0f, -0.0429383f, 1.0429383f;
    for (size_t i = 0; i < planes[0].values.size(); ++i)
    {
        const Eigen::Vector3f rgb = to_srgb * Eigen::Vector3f(planes[0].values[i], planes[1].values[i], planes[2].values[i]);
        for (int c = 0; c < 3; ++c)
            planes[c].values[i] = rgb[c];
    }
}

/// Standard deviation of the luminance in a square around each pixel, with sums that move along.
class TextureRows
{
public:
    TextureRows(model::Size size, int side) : m_size(size), m_side(side), m_sums(size.width), m_squares(size.width) {}

    /// The function gives the luminance of a row, 0 to 1020.
    template <typename RowOf>
    void next(int y, const RowOf & row_of, std::vector<float> & result)
    {
        const int first = y - m_side / 2;
        if (y == 0)
            for (int i = 0; i < m_side; ++i)
                change(row_of(clampRow(first + i)), 1);
        else
        {
            change(row_of(clampRow(first - 1)), -1);
            change(row_of(clampRow(first + m_side - 1)), 1);
        }
        const auto column = [&](int x) { return std::clamp(x, 0, m_size.width - 1); };
        int64_t sum = 0, squares = 0;
        for (int i = 0; i < m_side; ++i)
        {
            sum += m_sums[column(i - m_side / 2)];
            squares += m_squares[column(i - m_side / 2)];
        }
        const double count = double(m_side) * m_side;
        for (int x = 0; x < m_size.width; ++x)
        {
            const double mean = double(sum) / count;
            result[x] = float(std::sqrt(std::max(double(squares) / count - mean * mean, 0.0))) / MAX_LUMINANCE;
            const int leaving = column(x - m_side / 2), coming = column(x - m_side / 2 + m_side);
            sum += m_sums[coming] - m_sums[leaving];
            squares += m_squares[coming] - m_squares[leaving];
        }
    }
private:
    int clampRow(int y) const { return std::clamp(y, 0, m_size.height - 1); }

    void change(const uint16_t * row, int sign)
    {
        for (int x = 0; x < m_size.width; ++x)
        {
            m_sums[x] += sign * int(row[x]);
            m_squares[x] += int64_t(sign) * row[x] * row[x];
        }
    }

    model::Size m_size;
    int m_side;
    std::vector<int64_t> m_sums, m_squares;
};
}

model::Size comparedSize(model::Size preview)
{
    const int width = std::min(COMPARED_WIDTH, preview.width) / 2 * 2;
    return {width, int(std::lround(double(preview.height) * width / preview.width)) / 2 * 2};
}

PicturePlanes readPicture(const model::Image & preview, model::PreviewColours colours)
{
    const model::Size target = comparedSize(preview.size);
    const std::array<float, 256> linear = linearTable(colours);
    const int width = preview.size.width;
    const int channels = preview.format == model::OutputFormat::Rgba8 ? 4 : 3;
    const uint8_t * pixels = reinterpret_cast<const uint8_t *>(preview.pixels.data());

    std::vector<uint16_t> luminances(size_t(width) * preview.size.height);
    for (size_t i = 0; i < luminances.size(); ++i)
        luminances[i] = uint16_t(pixels[i * channels] + 2 * pixels[i * channels + 1] + pixels[i * channels + 2]);

    std::array<RowReducer, 3> reducers{RowReducer(preview.size, target), RowReducer(preview.size, target),
                                       RowReducer(preview.size, target)};
    RowReducer texture(preview.size, target);
    TextureRows deviations(preview.size, std::max(3, 4 * width / target.width));
    std::vector<float> line(width);
    for (int y = 0; y < preview.size.height; ++y)
    {
        const uint8_t * row = pixels + size_t(y) * width * channels;
        for (int c = 0; c < 3; ++c)
        {
            for (int x = 0; x < width; ++x)
                line[x] = linear[row[x * channels + c]];
            reducers[c].add(line.data());
        }
        deviations.next(y, [&](int from) { return luminances.data() + size_t(from) * width; }, line);
        texture.add(line.data());
    }
    PicturePlanes result{{reducers[0].take(), reducers[1].take(), reducers[2].take()}, texture.take()};
    if (colours == model::PreviewColours::AdobeRgb)
        adobeToSrgb(result.linear);
    return result;
}
}
