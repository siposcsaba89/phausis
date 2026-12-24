#pragma once

#include <span>
#include <vector>
#include <model/image.h>

namespace lookfit
{
/// One channel of a picture.
struct Plane
{
    model::Size size;
    std::vector<float> values;

    Plane() = default;
    explicit Plane(model::Size s) : size(s), values(size_t(s.width) * s.height) {}

    float * row(int y) { return values.data() + size_t(y) * size.width; }
    const float * row(int y) const { return values.data() + size_t(y) * size.width; }
    /// Straight between pixels, and the nearest edge outside.
    float at(double x, double y) const;
};

/// Makes a picture smaller while its rows come in, each new pixel is the mean of the area it covers.
class RowReducer
{
public:
    RowReducer(model::Size source, model::Size target);

    void add(const float * row);
    /// After the last row.
    Plane take() { return std::move(m_result); }
private:
    model::Size m_source;
    Plane m_result;
    std::vector<float> m_line;
    int m_row = 0;
};

Plane reduce(const Plane & plane, model::Size target);
/// Counterclockwise.
Plane turned(const Plane & plane, int quarter_turns);
Plane blurred(const Plane & plane, double sigma);
/// Mean of 2 x 2 pixels.
Plane halved(const Plane & plane);
/// 0.25 red + 0.5 green + 0.25 blue.
Plane luminance(std::span<const Plane, 3> rgb);
}
