#include "alignment.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include "fft2d.h"
#include "statistics.h"

namespace lookfit
{
namespace
{
const int BLOCK = 96;
const int BLOCK_STEP = 80;
const int BORDER = 8;
const int MIN_BLOCKS = 24;
const int ROUNDS = 3;
const int REWEIGHTINGS = 15;
const float MIN_CONTRAST = 0.01f;
const float MIN_CORRELATION = 0.5f;
const double MAX_SHIFT = 12.0;

struct BlockShift
{
    Eigen::Vector2d at;
    Eigen::Vector2d shift;
};

/// Fine structure, independent of the exposure.
Plane structure(Plane plane)
{
    for (float & value : plane.values)
        value = std::log(value + 0.02f);
    Plane fine = blurred(plane, 0.7);
    const Plane coarse = blurred(plane, 8.0);
    for (size_t i = 0; i < fine.values.size(); ++i)
        fine.values[i] -= coarse.values[i];
    return fine;
}

Plane warped(const Plane & plane, const Alignment & alignment, float gain)
{
    Plane result(plane.size);
    for (int y = 0; y < plane.size.height; ++y)
        for (int x = 0; x < plane.size.width; ++x)
        {
            const Eigen::Vector2d place = alignment({double(x), double(y)});
            result.row(y)[x] = gain * plane.at(place.x(), place.y());
        }
    return result;
}

/// Place of the top of a parabola through three neighbours, relative to the middle one.
double peakOffset(float before, float middle, float after)
{
    const float bend = before - 2.0f * middle + after;
    return bend < 0.0f ? 0.5 * (before - after) / bend : 0.0;
}

class BlockMatcher
{
public:
    BlockMatcher() : m_fft({BLOCK, BLOCK})
    {
        for (int i = 0; i < BLOCK; ++i)
            m_window[i] = float(0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * i / (BLOCK - 1)));
    }

    std::vector<BlockShift> match(const Plane & picture, const Plane & raw)
    {
        std::vector<BlockShift> shifts;
        for (int y = BORDER; y < picture.size.height - BLOCK - BORDER; y += BLOCK_STEP)
            for (int x = BORDER; x < picture.size.width - BLOCK - BORDER; x += BLOCK_STEP)
                if (const auto shift = matchBlock(picture, raw, x, y))
                    shifts.push_back({{x + BLOCK / 2.0, y + BLOCK / 2.0}, *shift});
        return shifts;
    }
private:
    using Block = Eigen::Matrix<float, BLOCK, BLOCK, Eigen::RowMajor>;

    std::optional<Eigen::Vector2d> matchBlock(const Plane & picture, const Plane & raw, int x, int y)
    {
        using Rows = Eigen::Map<const Block, 0, Eigen::OuterStride<>>;
        Block p = Rows(picture.row(y) + x, Eigen::OuterStride<>(picture.size.width));
        Block r = Rows(raw.row(y) + x, Eigen::OuterStride<>(raw.size.width));
        p.array() -= p.mean();
        r.array() -= r.mean();
        if (p.norm() < MIN_CONTRAST * BLOCK || r.norm() < MIN_CONTRAST * BLOCK)
            return std::nullopt;
        for (Block * block : {&p, &r})
            *block = m_window.asDiagonal() * *block * m_window.asDiagonal();
        const float size = p.norm() * r.norm();

        // Both blocks are real, so one transform has the spectra of both.
        for (int i = 0; i < BLOCK * BLOCK; ++i)
            m_values[i] = {p.data()[i], r.data()[i]};
        m_fft.forward(m_values);
        for (int v = 0; v < BLOCK; ++v)
            for (int u = 0; u < BLOCK; ++u)
            {
                const std::complex<float> a = m_values[v * BLOCK + u];
                const std::complex<float> b = std::conj(m_values[(BLOCK - v) % BLOCK * BLOCK + (BLOCK - u) % BLOCK]);
                const std::complex<float> of_picture = 0.5f * (a + b);
                const std::complex<float> of_raw = std::complex<float>(0.0f, -0.5f) * (a - b);
                m_products[v * BLOCK + u] = std::conj(of_picture) * of_raw;
            }
        m_fft.inverse(m_products);

        const auto value = [&](int px, int py) {
            return m_products[(py + BLOCK) % BLOCK * BLOCK + (px + BLOCK) % BLOCK].real() / size;
        };
        const auto peak = std::ranges::max_element(m_products, {}, [](const std::complex<float> & c) { return c.real(); });
        const int px = int(peak - m_products.begin()) % BLOCK, py = int(peak - m_products.begin()) / BLOCK;
        const float middle = value(px, py);
        Eigen::Vector2d shift(px + peakOffset(value(px - 1, py), middle, value(px + 1, py)),
            py + peakOffset(value(px, py - 1), middle, value(px, py + 1)));
        for (double & s : shift)
            if (s > BLOCK / 2.0)
                s -= BLOCK;
        if (middle <= MIN_CORRELATION || shift.cwiseAbs().maxCoeff() >= MAX_SHIFT)
            return std::nullopt;
        return shift;
    }

    Fft2d m_fft;
    Eigen::Matrix<float, BLOCK, 1> m_window;
    Fft2d::Values m_values = Fft2d::Values(BLOCK * BLOCK), m_products = Fft2d::Values(BLOCK * BLOCK);
};

std::optional<double> medianShift(const std::vector<BlockShift> & blocks)
{
    if (blocks.empty())
        return std::nullopt;
    std::vector<double> lengths;
    for (const BlockShift & block : blocks)
        lengths.push_back(block.shift.norm());
    return median(std::move(lengths));
}

/// Least squares in which blocks that do not fit count less and less.
Alignment::Correction fitCorrection(const std::vector<BlockShift> & blocks, model::Size size)
{
    const Eigen::Index count = Eigen::Index(blocks.size());
    Eigen::Matrix<double, Eigen::Dynamic, 8> basis(count * 2, 8);
    Eigen::VectorXd shifts(count * 2);
    for (Eigen::Index i = 0; i < count; ++i)
    {
        basis.middleRows<2>(i * 2) = Alignment::basis(size, blocks[i].at);
        shifts.segment<2>(i * 2) = blocks[i].shift;
    }
    Eigen::VectorXd weights = Eigen::VectorXd::Ones(count * 2);
    Alignment::Correction correction;
    for (int i = 0; i < REWEIGHTINGS; ++i)
    {
        correction = (weights.asDiagonal() * basis).colPivHouseholderQr().solve(weights.cwiseProduct(shifts));
        const Eigen::ArrayXd errors = (basis * correction - shifts).array().abs();
        const double usual = 1.5 * median(std::vector<double>(errors.begin(), errors.end())) + 0.05;
        weights = (1.0 + (errors / usual).square()).inverse().sqrt();
    }
    return correction;
}
}

FineMatch matchFinely(const Plane & picture, const Plane & raw, const Alignment & rough, const std::atomic<bool> & stop)
{
    const Plane target = structure(picture);
    const float gain = median(picture.values) / std::max(median(raw.values), 1e-6f);
    BlockMatcher matcher;
    const auto measure = [&](const Alignment & alignment) {
        return matcher.match(target, structure(warped(raw, alignment, gain)));
    };

    Alignment alignment = rough;
    std::vector<BlockShift> blocks = measure(alignment);
    FineMatch best{alignment, medianShift(blocks)};
    for (int round = 0; round < ROUNDS && blocks.size() >= MIN_BLOCKS && !stop; ++round)
    {
        alignment.correction += fitCorrection(blocks, picture.size);
        blocks = measure(alignment);
        if (const auto residual = medianShift(blocks); residual && *residual < *best.residual)
            best = {alignment, residual};
    }
    return best;
}
}
