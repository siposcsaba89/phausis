#include "fringe_measurement.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <thread>
#include <vector>
#include "checks.h"
#include "render/lens_measurement.h"
#include <model/append.h>

namespace render
{
namespace
{
constexpr int32_t SITES = 24; /// of one colour along the side of a block
constexpr int32_t PADDED = SITES + 2;
constexpr int32_t BLOCK = 2 * SITES;
constexpr int32_t REACH = 8; /// pixels around a block that are read
constexpr int32_t PATCH = BLOCK + 2 * REACH;
constexpr unsigned THREADS = 4;

constexpr float CLIPPED = 0.9f; /// of the white level
constexpr float SMALLEST_CONTRAST = 1e-6f; /// variance of green in a block
constexpr double LARGEST_SHIFT = 4.0; /// pixels
constexpr double LARGEST_ERROR = 0.15; /// pixels
constexpr double SCENE_ERROR = 0.05; /// pixels, of a block without noise
constexpr size_t FEWEST_BLOCKS = 30;
constexpr size_t FEWEST_BLOCKS_ON_ONE_SIDE = 300;
constexpr double LARGEST_DISAGREEMENT = 0.8; /// pixels between two halves of a photo
constexpr double LARGEST_OFFSET = 1.5; /// pixels

/// Away from the centre, but the same everywhere for x and y: those are of a lens whose parts are not exactly in line.
struct Shift
{
    double linear = 0.0; /// pixels at the distance 1
    double cubic = 0.0;
    double x = 0.0;
    double y = 0.0;

    double at(double distance) const { return (linear + cubic * distance * distance) * distance; }
};

/// Of a colour at one place, away from the centre when positive.
struct Sample
{
    double distance;
    Eigen::Vector2d direction; /// away from the centre
    double shift;
    double weight;

    double fromCentre(const Shift & common) const { return shift - direction.dot(Eigen::Vector2d(common.x, common.y)); }
};

struct Raw
{
    const model::SensorInfo & sensor;
    std::span<const std::byte> samples;
    float black;
    float scale;
    std::array<int32_t, 2> red_site; /// x and y, blue is on the other diagonal place

    float at(int32_t x, int32_t y) const
    {
        const color::Rect2i & area = sensor.linearization.active_area;
        const size_t index = size_t(area.y + y) * sensor.size.width + (area.x + x);
        uint32_t value;
        if (sensor.mosaic.data_format == color::SampleType::UInt8)
            value = std::to_integer<uint32_t>(samples[index]);
        else
            value = std::to_integer<uint32_t>(samples[2 * index]) | std::to_integer<uint32_t>(samples[2 * index + 1]) << 8;
        const std::vector<uint16_t> & table = sensor.linearization.linearization_table;
        if (!table.empty())
            value = table[std::min<size_t>(value, table.size() - 1)];
        return (float(value) - black) * scale;
    }
};

std::array<int32_t, 2> redSite(color::MosaicInfo::Pattern pattern)
{
    switch (pattern)
    {
    case color::MosaicInfo::PATTERN_GRBG: return {1, 0};
    case color::MosaicInfo::PATTERN_GBRG: return {0, 1};
    case color::MosaicInfo::PATTERN_BGGR: return {1, 1};
    default: return {0, 0};
    }
}

using Sites = std::array<std::array<float, PADDED>, PADDED>;

void smooth(Sites & sites)
{
    for (auto & row : sites)
    {
        float before = row[0];
        for (int32_t x = 1; x < PADDED - 1; ++x)
        {
            const float now = row[x];
            row[x] = 0.25f * (before + 2.0f * now + row[x + 1]);
            before = now;
        }
    }
    std::array<float, PADDED> before = sites[0];
    for (int32_t y = 1; y < PADDED - 1; ++y)
    {
        const std::array<float, PADDED> now = sites[y];
        for (int32_t x = 0; x < PADDED; ++x)
            sites[y][x] = 0.25f * (before[x] + 2.0f * now[x] + sites[y + 1][x]);
        before = now;
    }
}

struct Found
{
    double shift;
    double weight;
};

/// Compares a colour with green, which is moved by the known shift first. Finds the rest of the shift from
/// colour = a * green + b + a * rest * (slope of green in this direction).
std::optional<Found> compare(const Sites & colour, const Sites & green, float dx, float dy)
{
    float sum_g = 0, sum_s = 0, sum_c = 0, gg = 0, ss = 0, gs = 0, cg = 0, cs = 0, cc = 0;
    const float middle_g = green[PADDED / 2][PADDED / 2], middle_c = colour[PADDED / 2][PADDED / 2];
    for (int32_t y = 1; y < PADDED - 1; ++y)
        for (int32_t x = 1; x < PADDED - 1; ++x)
        {
            const float g = green[y][x] - middle_g, c = colour[y][x] - middle_c;
            const float s = 0.25f * (dx * (green[y][x + 1] - green[y][x - 1]) + dy * (green[y + 1][x] - green[y - 1][x]));
            sum_g += g;
            sum_s += s;
            sum_c += c;
            gg += g * g;
            ss += s * s;
            gs += g * s;
            cg += c * g;
            cs += c * s;
            cc += c * c;
        }
    constexpr double COUNT = SITES * SITES;
    const auto variance = [&](float product, float a, float b) { return product / COUNT - double(a) * b / (COUNT * COUNT); };
    const double GG = variance(gg, sum_g, sum_g), SS = variance(ss, sum_s, sum_s), GS = variance(gs, sum_g, sum_s);
    const double CG = variance(cg, sum_c, sum_g), CS = variance(cs, sum_c, sum_s), CC = variance(cc, sum_c, sum_c);
    const double determinant = GG * SS - GS * GS;
    if (GG < SMALLEST_CONTRAST || determinant <= 0.0)
        return std::nullopt;
    const double a = (CG * SS - CS * GS) / determinant;
    const double moved = (CS * GG - CG * GS) / determinant;
    const double rest = std::max(CC - a * CG - moved * CS, 1e-12);
    if (a < 0.05 || rest > 0.15 * CC)
        return std::nullopt;
    const double error = rest * GG / determinant / COUNT / (a * a);
    if (error > LARGEST_ERROR * LARGEST_ERROR || std::abs(moved / a) > LARGEST_SHIFT)
        return std::nullopt;
    return Found{moved / a, 1.0 / (error + SCENE_ERROR * SCENE_ERROR)};
}

struct Samples
{
    std::array<std::vector<Sample>, 2> colours;
};

void measureBlock(const Raw & raw, int32_t left, int32_t top, const std::array<Shift, 2> & known, Samples & result)
{
    const color::Rect2i & area = raw.sensor.linearization.active_area;
    const double x = left + BLOCK / 2 - area.w / 2.0, y = top + BLOCK / 2 - area.h / 2.0;
    const double length = std::hypot(x, y);
    const double unit = std::min(area.w, area.h) / 2.0;
    if (length < BLOCK)
        return;
    const float dx = float(x / length), dy = float(y / length);

    std::array<std::array<float, PATCH>, PATCH> patch;
    float brightest = 0.0f;
    for (int32_t j = 0; j < PATCH; ++j)
        for (int32_t i = 0; i < PATCH; ++i)
        {
            patch[j][i] = raw.at(left - REACH + i, top - REACH + j);
            brightest = std::max(brightest, patch[j][i]);
        }
    if (brightest > CLIPPED)
        return;
    const auto greenAt = [&](int32_t i, int32_t j) {
        const bool is_green = ((i + raw.red_site[0]) + (j + raw.red_site[1])) & 1;
        return is_green ? patch[j][i] : 0.25f * (patch[j][i - 1] + patch[j][i + 1] + patch[j - 1][i] + patch[j + 1][i]);
    };

    for (size_t colour = 0; colour < 2; ++colour)
    {
        const double from_centre = known[colour].at(length / unit);
        const Eigen::Vector2d move(from_centre * dx + known[colour].x, from_centre * dy + known[colour].y);
        if (move.cwiseAbs().maxCoeff() > LARGEST_SHIFT)
            continue;
        const int32_t first_x = REACH - 2 + (raw.red_site[0] ^ int32_t(colour)), first_y = REACH - 2 + (raw.red_site[1] ^ int32_t(colour));
        const float move_x = float(move.x()), move_y = float(move.y());
        const int32_t whole_x = int32_t(std::floor(move_x)), whole_y = int32_t(std::floor(move_y));
        const float part_x = move_x - float(whole_x), part_y = move_y - float(whole_y);
        Sites sites, green;
        for (int32_t j = 0; j < PADDED; ++j)
            for (int32_t i = 0; i < PADDED; ++i)
            {
                const int32_t px = first_x + 2 * i, py = first_y + 2 * j;
                sites[j][i] = patch[py][px];
                const int32_t gx = px + whole_x, gy = py + whole_y;
                green[j][i] = move.isZero() ? greenAt(gx, gy) :
                    (1.0f - part_y) * ((1.0f - part_x) * greenAt(gx, gy) + part_x * greenAt(gx + 1, gy)) +
                    part_y * ((1.0f - part_x) * greenAt(gx, gy + 1) + part_x * greenAt(gx + 1, gy + 1));
            }
        smooth(sites);
        smooth(green);
        if (const auto found = compare(sites, green, dx, dy))
            result.colours[colour].push_back(
                {length / unit, {dx, dy}, move.dot(Eigen::Vector2d(dx, dy)) + found->shift, found->weight});
    }
}

/// Every second block, like the black fields of a chess board.
Samples measureBlocks(const Raw & raw, const std::array<Shift, 2> & known)
{
    const color::Rect2i & area = raw.sensor.linearization.active_area;
    const int32_t columns = (area.w - 2 * REACH) / BLOCK, rows = (area.h - 2 * REACH) / BLOCK;
    std::array<Samples, THREADS> parts;
    {
        std::vector<std::jthread> threads;
        for (unsigned thread = 0; thread < THREADS; ++thread)
            threads.emplace_back([&, thread] {
                for (int32_t row = int32_t(thread); row < rows; row += THREADS)
                    for (int32_t column = row & 1; column < columns; column += 2)
                        measureBlock(raw, REACH + column * BLOCK, REACH + row * BLOCK, known, parts[thread]);
            });
    }
    Samples result = std::move(parts[0]);
    for (size_t part = 1; part < parts.size(); ++part)
        for (size_t colour = 0; colour < 2; ++colour)
            model::append(result.colours[colour], parts[part].colours[colour]);
    return result;
}

/// Blocks that do not fit to the others count less in each round.
template <int TERMS, typename Terms, typename Wanted>
std::optional<Eigen::Vector<double, TERMS>> fit(const std::vector<Sample> & samples, Terms termsOf, Wanted wantedOf)
{
    using Vector = Eigen::Vector<double, TERMS>;
    if (samples.size() < FEWEST_BLOCKS)
        return std::nullopt;
    Vector result = Vector::Zero();
    double usual_error = 0.0;
    std::vector<double> errors(samples.size());
    for (int round = 0; round < 15; ++round)
    {
        Eigen::Matrix<double, TERMS, TERMS> products = Eigen::Matrix<double, TERMS, TERMS>::Zero();
        Vector sums = Vector::Zero();
        for (const Sample & sample : samples)
        {
            const Vector terms = termsOf(sample);
            const double wanted = wantedOf(sample);
            double weight = sample.weight;
            if (round > 0)
            {
                const double ratio = (wanted - result.dot(terms)) / (2.0 * usual_error);
                weight /= (1.0 + ratio * ratio) * (1.0 + ratio * ratio);
            }
            products.noalias() += weight * terms * terms.transpose();
            sums += weight * wanted * terms;
        }
        const Eigen::LDLT<Eigen::Matrix<double, TERMS, TERMS>> solver(products);
        if (!(solver.rcond() > 1e-9))
            return std::nullopt;
        result = solver.solve(sums);
        for (size_t i = 0; i < samples.size(); ++i)
            errors[i] = std::abs(wantedOf(samples[i]) - result.dot(termsOf(samples[i])));
        std::ranges::nth_element(errors, errors.begin() + errors.size() / 2);
        usual_error = std::max(1.48 * errors[errors.size() / 2], 0.02);
    }
    return result;
}

std::optional<Shift> fitWhole(const std::vector<Sample> & samples)
{
    const auto found = fit<4>(samples,
        [](const Sample & sample) {
            const double distance = sample.distance;
            return Eigen::Vector4d(distance, distance * distance * distance, sample.direction.x(), sample.direction.y());
        },
        [](const Sample & sample) { return sample.shift; });
    if (!found)
        return std::nullopt;
    return Shift{(*found)[0], (*found)[1], (*found)[2], (*found)[3]};
}

std::optional<Shift> fitHalf(const std::vector<Sample> & samples, const Shift & whole)
{
    const auto found = fit<2>(samples,
        [](const Sample & sample) { return Eigen::Vector2d(sample.distance, std::pow(sample.distance, 3)); },
        [&](const Sample & sample) { return sample.fromCentre(whole); });
    if (!found)
        return std::nullopt;
    return Shift{.linear = (*found)[0], .cubic = (*found)[1]};
}

/// Left with right and top with bottom. One of the two is enough for a photo with an empty side, such as the sky.
bool halvesAgree(const std::vector<Sample> & samples, const Shift & whole)
{
    int compared = 0;
    for (int side = 0; side < 2; ++side)
    {
        std::array<std::vector<Sample>, 2> halves;
        for (const Sample & sample : samples)
            halves[sample.direction[side] < 0.0].push_back(sample);
        const auto a = fitHalf(halves[0], whole), b = fitHalf(halves[1], whole);
        if (!a || !b)
            continue;
        ++compared;
        for (const double distance : {1.0, 1.5})
            if (std::abs(a->at(distance) - b->at(distance)) > LARGEST_DISAGREEMENT)
                return false;
    }
    return compared == 2 || (compared == 1 && samples.size() >= FEWEST_BLOCKS_ON_ONE_SIDE);
}

color::RadialScale scaleFor(const Shift & shift, double unit)
{
    color::RadialScale scale;
    scale.coefficients[0] = 1.0 - SHARE_AFTER_DEMOSAICING * shift.linear / unit;
    scale.coefficients[2] = -SHARE_AFTER_DEMOSAICING * shift.cubic / unit;
    return scale;
}

Eigen::Vector2d offsetFor(const Shift & shift)
{
    return -SHARE_AFTER_DEMOSAICING * Eigen::Vector2d(shift.x, shift.y);
}
}

std::optional<color::Fringes> measureFringes(const model::SensorInfo & sensor, std::span<const std::byte> samples)
{
    if (sensor.mosaic.pattern == color::MosaicInfo::PATTERN_XTRANS)
        return std::nullopt;
    const color::LinearizationInfo & levels = sensor.linearization;
    const Raw raw{sensor, samples, levels.black_level, 1.0f / (levels.white_level - levels.black_level), redSite(sensor.mosaic.pattern)};
    std::array<Shift, 2> shifts;
    Samples found;
    for (int round = 0; round < 2; ++round)
    {
        found = measureBlocks(raw, shifts);
        for (size_t colour = 0; colour < 2; ++colour)
        {
            const auto shift = fitWhole(found.colours[colour]);
            if (!shift || std::hypot(shift->x, shift->y) > LARGEST_OFFSET || std::abs(shift->at(1.0)) > LARGEST_SHIFT || std::abs(shift->at(1.8)) > LARGEST_SHIFT)
                return std::nullopt;
            shifts[colour] = *shift;
        }
    }
    if (!halvesAgree(found.colours[0], shifts[0]) || !halvesAgree(found.colours[1], shifts[1]))
        return std::nullopt;
    const double unit = std::min(levels.active_area.w, levels.active_area.h) / 2.0;
    return color::Fringes{.unit = unit, .red = scaleFor(shifts[0], unit), .blue = scaleFor(shifts[1], unit),
        .red_offset = offsetFor(shifts[0]), .blue_offset = offsetFor(shifts[1])};
}

void measureLens(model::PhotoInfo & info, std::span<const std::byte> samples)
{
    const bool is_exact = info.lens.fringes && info.lens.fringes_source != model::LensDataSource::LensList;
    if (is_exact || !checkSensor(info.sensor) || samples.size() != sampleBytes(info.sensor))
        return;
    if (auto measured = measureFringes(info.sensor, samples))
    {
        info.lens.fringes = std::move(measured);
        info.lens.fringes_source = model::LensDataSource::Measured;
    }
}
}
