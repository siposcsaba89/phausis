#include "alignment.h"

#include <algorithm>
#include <cmath>
#include <color/srgb.h>
#include "fft2d.h"
#include "statistics.h"

namespace lookfit
{
namespace
{
const int SMALL_WIDTH = 320;
const int SCALES = 21;
const double MIN_SCALE = 0.95;
const double SCALE_STEP = 0.005;
const float LOG_OFFSET = 1e-3f;

Plane normalised(Plane plane)
{
    Eigen::Map<Eigen::ArrayXf> values(plane.values.data(), Eigen::Index(plane.values.size()));
    const float mean = values.mean();
    const float deviation = std::sqrt((values - mean).square().mean()) + 1e-9f;
    values = (values - mean) / deviation;
    return plane;
}

/// A length for which the transform is fast.
int fastLength(int length)
{
    for (;; ++length)
    {
        int rest = length;
        for (const int factor : {2, 3, 5})
            while (rest % factor == 0)
                rest /= factor;
        if (rest == 1)
            return length;
    }
}

Plane scaled(const Plane & plane, const Alignment & alignment)
{
    Plane result(plane.size);
    for (int y = 0; y < plane.size.height; ++y)
        for (int x = 0; x < plane.size.width; ++x)
        {
            const Eigen::Vector2d place = alignment({double(x), double(y)});
            result.row(y)[x] = plane.at(place.x(), place.y());
        }
    return result;
}

Plane displayLog(Plane plane, float white)
{
    for (float & value : plane.values)
        value = std::log(color::srgbEncode(value / white) + LOG_OFFSET);
    return plane;
}
}

RoughMatch matchRoughly(const Plane & picture, const Plane & raw)
{
    const model::Size small{SMALL_WIDTH, fastLength(int(double(picture.size.height) * SMALL_WIDTH / picture.size.width))};
    const Plane target = normalised(displayLog(reduce(picture, small), 1.0f));

    Fft2d fft(small);
    Fft2d::Values spectrum(target.values.begin(), target.values.end());
    fft.forward(spectrum);

    const bool is_upright = raw.size == picture.size;
    const Plane reduced_raw = reduce(raw, is_upright ? small : model::Size{small.height, small.width});
    const Plane small_raw = displayLog(reduced_raw, std::max(percentile(reduced_raw.values, 99.0), 1e-6f));
    RoughMatch best;
    best.correlation = -1.0;
    const auto compare = [&](double correlation, size_t at, int turns, double scale) {
        if (correlation <= best.correlation)
            return;
        const int x = int(at) % small.width, y = int(at) / small.width;
        best.correlation = correlation;
        best.quarter_turns = turns;
        best.alignment.size = picture.size;
        best.alignment.scale = scale;
        best.alignment.shift = {
            double(x <= small.width / 2 ? x : x - small.width) * picture.size.width / small.width,
            double(y <= small.height / 2 ? y : y - small.height) * picture.size.height / small.height};
    };
    const auto scale_at = [](int i) { return MIN_SCALE + i * SCALE_STEP; };
    for (const int turns : {is_upright ? 0 : 1, is_upright ? 2 : 3})
    {
        const Plane raw_turned = turned(small_raw, turns);
        // The transform takes complex values, so two sizes are tried at once. The second one comes back as minus imaginary.
        for (int i = 0; i < SCALES; i += 2)
        {
            const Plane first = normalised(scaled(raw_turned, {small, scale_at(i)}));
            const Plane second = normalised(scaled(raw_turned, {small, scale_at(std::min(i + 1, SCALES - 1))}));
            Fft2d::Values values(first.values.size());
            for (size_t k = 0; k < values.size(); ++k)
                values[k] = {first.values[k], second.values[k]};
            fft.forward(values);
            for (size_t k = 0; k < values.size(); ++k)
                values[k] = spectrum[k] * std::conj(values[k]);
            fft.inverse(values);
            const auto highest = std::ranges::max_element(values, {}, [](const std::complex<float> & v) { return v.real(); });
            const auto lowest = std::ranges::min_element(values, {}, [](const std::complex<float> & v) { return v.imag(); });
            const double count = double(values.size());
            compare(highest->real() / count, size_t(highest - values.begin()), turns, scale_at(i));
            compare(-lowest->imag() / count, size_t(lowest - values.begin()), turns, scale_at(std::min(i + 1, SCALES - 1)));
        }
    }
    return best;
}
}
