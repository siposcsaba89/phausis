#include <dng_corrections.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <utility>
#include <dng_bad_pixels.h>
#include <dng_exceptions.h>
#include <dng_gain_map.h>
#include <dng_lens_correction.h>
#include <dng_misc_opcodes.h>
#include <dng_opcode_list.h>
#include <dng_opcodes.h>
#include <color/mosaic.h>

namespace rawio
{
namespace
{
const float LARGEST_DIFFERENCE_OF_GREENS = 0.005f;
const float LARGEST_GAIN = 64.0f;
const int32 MOST_POINTS = 1024; /// in one direction

std::string nameOf(const dng_opcode & opcode)
{
    switch (opcode.OpcodeID())
    {
    case dngOpcode_WarpRectilinear: return "WarpRectilinear";
    case dngOpcode_WarpFisheye: return "WarpFisheye";
    case dngOpcode_FixVignetteRadial: return "FixVignetteRadial";
    case dngOpcode_FixBadPixelsConstant: return "FixBadPixelsConstant";
    case dngOpcode_FixBadPixelsList: return "FixBadPixelsList";
    case dngOpcode_TrimBounds: return "TrimBounds";
    case dngOpcode_MapTable: return "MapTable";
    case dngOpcode_MapPolynomial: return "MapPolynomial";
    case dngOpcode_GainMap: return "GainMap";
    case dngOpcode_DeltaPerRow: return "DeltaPerRow";
    case dngOpcode_DeltaPerColumn: return "DeltaPerColumn";
    case dngOpcode_ScalePerRow: return "ScalePerRow";
    case dngOpcode_ScalePerColumn: return "ScalePerColumn";
    case dngOpcode_WarpRectilinear2: return "WarpRectilinear2";
    default: return std::format("opcode {}", opcode.OpcodeID());
    }
}

std::optional<color::Vignetting> readVignetting(const dng_opcode_FixVignetteRadial & fix, const Eigen::Vector2i & sensor_size)
{
    const int STEPS = 32;
    const dng_vignette_radial_params & params = fix.Params();
    if (!params.IsValid())
        return std::nullopt;
    std::vector<double> light;
    for (int step = 0; step <= STEPS; ++step)
    {
        const double square = double(step * step) / (STEPS * STEPS);
        double gain = 0.0;
        for (size_t term = params.fParams.size(); term-- > 0;)
            gain = (gain + params.fParams[term]) * square;
        light.push_back(1.0 / (1.0 + gain));
    }
    const Eigen::Vector2d centre(params.fCenter.h, params.fCenter.v);
    const color::Vignetting result{.centre = centre,
        .unit = centre.cwiseMax(Eigen::Vector2d::Ones() - centre).cwiseProduct(sensor_size.cast<double>()).norm(),
        .light = color::fitRadialScale(light)};
    return result.isUsable(sensor_size) ? std::optional(result) : std::nullopt;
}

/// Its shares along a circle are left out, they are for tilted lenses.
model::LensInfo readWarp(const dng_opcode_BaseWarpRectilinear & warp, const dng_negative & negative, const Eigen::Vector2i & sensor_size)
{
    const int STEPS = 32;
    model::LensInfo result;
    const dng_warp_params_rectilinear & params = warp.Params();
    if (!params.IsValid() || !params.IsValidForNegative(negative))
        return result;
    const Eigen::Vector2d centre(params.fCenter.h, params.fCenter.v);
    const Eigen::Vector2d sensor = sensor_size.cast<double>();
    const double unit = centre.cwiseMax(Eigen::Vector2d::Ones() - centre).cwiseProduct(sensor).norm();
    const uint32 green = params.fPlanes > 1 ? 1 : 0;
    const auto ratio = [&](uint32 plane, double distance) { return params.EvaluateRatio(plane, distance * distance); };

    std::array<std::vector<double>, 3> scales;
    for (int step = 0; step <= STEPS; ++step)
    {
        const double on_sensor = double(step) / STEPS;
        scales[1].push_back(ratio(green, on_sensor));
        double straight = on_sensor;
        for (int round = 0; round < 30; ++round)
            straight = on_sensor / ratio(green, straight);
        for (const uint32 plane : {0, 2})
            scales[plane].push_back(ratio(params.fPlanes > 2 ? plane : green, straight) / ratio(green, straight));
    }
    if (!std::ranges::all_of(scales, [](const std::vector<double> & plane) {
            return std::ranges::all_of(plane, [](double scale) { return scale > 0.5 && scale < 2.0; });
        }))
        return result;
    if (warp.HasDistort())
        result.distortion = color::fillFrame({.centre = centre, .unit = unit, .scale = color::fitRadialScale(scales[1])}, sensor_size);
    if (warp.HasLateralCA())
        result.fringes = color::Fringes{.centre = centre, .unit = unit,
            .red = color::fitRadialScale(scales[0]), .blue = color::fitRadialScale(scales[2])};
    return result;
}

color::PointGrid gridOf(const dng_gain_map & map)
{
    const auto step = [](int32 points, double spacing) { return points > 1 ? spacing : 1.0; };
    return {map.Points().h, map.Points().v, {map.Origin().h, map.Origin().v},
        {step(map.Points().h, map.Spacing().h), step(map.Points().v, map.Spacing().v)}};
}

bool isUsable(const color::PointGrid & grid)
{
    return grid.columns > 0 && grid.rows > 0 && grid.columns <= MOST_POINTS && grid.rows <= MOST_POINTS &&
        grid.first.allFinite() && grid.step.allFinite() && grid.step.minCoeff() > 1e-6;
}

/// Whether an area with this first pixel, end and step has all pixels of a kind, which come at every second place from first.
bool holdsAll(int32 start, int32 end, uint32 step, int32 first, int32 size)
{
    if (step != 1 && step != 2)
        return false;
    const int32 last = first + (size - 1 - first) / 2 * 2;
    return start <= first && last < end && (step == 1 || (first - start) % 2 == 0);
}

bool holdsNone(int32 start, int32 end, uint32 step, int32 first, int32 size)
{
    return start >= std::min(end, size) || (step == 2 && (start - first) % 2 != 0);
}

/// Collects maps for the four places of a mosaic, in rows of two. Finished colours have the same value at all of them.
class GainCollector
{
public:
    GainCollector(color::MosaicInfo::Pattern pattern, const Eigen::Vector2i & size) : m_pattern(pattern), m_size(size) {}

    bool add(const dng_opcode_GainMap & opcode, bool is_mosaic);
    std::optional<color::GainMap> result() const;
    bool hasDifferentGreens() const;
private:
    static constexpr size_t PLACES = 4;

    size_t colourOf(size_t place) const
    {
        return size_t(color::colourAt({.pattern = m_pattern == color::MosaicInfo::PATTERN_LINEAR ? color::MosaicInfo::PATTERN_RGGB : m_pattern},
            int32_t(place % 2), int32_t(place / 2)));
    }

    color::MosaicInfo::Pattern m_pattern;
    Eigen::Vector2i m_size;
    std::optional<color::PointGrid> m_grid;
    std::vector<std::array<float, PLACES>> m_gains{{1.0f, 1.0f, 1.0f, 1.0f}};
    std::array<bool, PLACES> m_varies{};
};

bool GainCollector::add(const dng_opcode_GainMap & opcode, bool is_mosaic)
{
    const dng_gain_map & map = opcode.GainMap();
    const dng_area_spec & spec = opcode.AreaSpec();
    const color::PointGrid grid = gridOf(map);
    if (!isUsable(grid))
        return false;
    const size_t points = size_t(grid.columns) * size_t(grid.rows);
    const auto gain = [&](size_t point, uint32 plane) {
        return map.Entry(uint32(point / size_t(grid.columns)), uint32(point % size_t(grid.columns)), std::min(plane, map.Planes() - 1));
    };
    bool is_neutral = true;
    for (size_t point = 0; point < points; ++point)
        for (uint32 plane = 0; plane < map.Planes(); ++plane)
        {
            if (!(gain(point, plane) > 0.0f && gain(point, plane) <= LARGEST_GAIN))
                return false;
            is_neutral &= gain(point, plane) == 1.0f;
        }
    if (is_neutral)
        return true;

    const dng_rect & area = spec.Area();
    std::array<bool, PLACES> is_meant{};
    for (size_t place = 0; place < PLACES; ++place)
    {
        const int32 x = int32(place % 2), y = int32(place / 2);
        const uint32 plane = is_mosaic ? 0 : uint32(colourOf(place));
        if (plane < spec.Plane() || plane - spec.Plane() >= spec.Planes() ||
            holdsNone(area.l, area.r, spec.ColPitch(), x, m_size.x()) || holdsNone(area.t, area.b, spec.RowPitch(), y, m_size.y()))
            continue;
        if (!holdsAll(area.l, area.r, spec.ColPitch(), x, m_size.x()) || !holdsAll(area.t, area.b, spec.RowPitch(), y, m_size.y()))
            return false;
        is_meant[place] = true;
    }
    const bool varies = points > 1;
    if (varies && m_grid && *m_grid != grid)
        return false;
    for (size_t place = 0; place < PLACES; ++place)
        if (varies && is_meant[place] && m_varies[place])
            return false;

    if (varies && !m_grid)
    {
        m_grid = grid;
        m_gains.resize(points, m_gains.front());
    }
    for (size_t place = 0; place < PLACES; ++place)
    {
        if (!is_meant[place])
            continue;
        m_varies[place] |= varies;
        const uint32 plane = is_mosaic ? 0 : uint32(colourOf(place));
        for (size_t point = 0; point < m_gains.size(); ++point)
            m_gains[point][place] *= gain(varies ? point : 0, plane);
    }
    return true;
}

std::optional<color::GainMap> GainCollector::result() const
{
    if (std::ranges::all_of(m_gains, [](const auto & gains) { return std::ranges::all_of(gains, [](float gain) { return gain == 1.0f; }); }))
        return std::nullopt;
    color::GainMap map{.grid = m_grid.value_or(color::PointGrid{}), .gains = {}};
    for (const std::array<float, PLACES> & gains : m_gains)
    {
        std::array<float, 3> colours{};
        for (size_t place = 0; place < PLACES; ++place)
            colours[colourOf(place)] += colourOf(place) == 1 ? 0.5f * gains[place] : gains[place];
        map.gains.push_back(colours);
    }
    return map;
}

bool GainCollector::hasDifferentGreens() const
{
    return std::ranges::any_of(m_gains, [&](const std::array<float, PLACES> & gains) {
        float least = LARGEST_GAIN * LARGEST_GAIN, most = 0.0f;
        for (size_t place = 0; place < PLACES; ++place)
            if (colourOf(place) == 1)
            {
                least = std::min(least, gains[place]);
                most = std::max(most, gains[place]);
            }
        return most > least * (1.0f + LARGEST_DIFFERENCE_OF_GREENS);
    });
}
}

void DngHost::ApplyOpcodeList(dng_opcode_list & list, dng_negative & negative, AutoPtr<dng_image> & image)
{
    for (uint32 i = list.Count(); i-- > 0;)
        if (dynamic_cast<const dng_opcode_Unknown *>(&list.Entry(i)))
            list.Remove(i);
    dng_host::ApplyOpcodeList(list, negative, image);
}

DngCorrections readCorrections(dng_host & host, dng_stream & stream, const dng_ifd & raw, const dng_negative & negative,
    color::MosaicInfo::Pattern pattern, const Eigen::Vector2i & size)
{
    DngCorrections result;
    const auto report = [&](const std::string & name) {
        if (std::ranges::find(result.not_applied, name) == result.not_applied.end())
            result.not_applied.push_back(name);
    };
    const bool is_mosaic = pattern != color::MosaicInfo::PATTERN_LINEAR;
    GainCollector gains(pattern, size);
    bool has_warp = false, has_vignetting = false;

    const auto apply = [&](const dng_opcode & opcode, int stage) {
        if (opcode.IsNOP())
            return true;
        if (stage < 3 && !is_mosaic)
            return !dynamic_cast<const dng_opcode_Unknown *>(&opcode);
        if (const auto * map = dynamic_cast<const dng_opcode_GainMap *>(&opcode))
            return stage > 1 && gains.add(*map, stage == 2);
        if (stage < 3)
            return false;
        if (const auto * warp = dynamic_cast<const dng_opcode_BaseWarpRectilinear *>(&opcode))
        {
            if (std::exchange(has_warp, true))
                return false;
            const model::LensInfo lens = readWarp(*warp, negative, size);
            result.lens.distortion = lens.distortion;
            result.lens.fringes = lens.fringes;
            return lens.distortion || lens.fringes;
        }
        if (const auto * fix = dynamic_cast<const dng_opcode_FixVignetteRadial *>(&opcode))
        {
            if (std::exchange(has_vignetting, true))
                return false;
            result.lens.vignetting = readVignetting(*fix, size);
            return result.lens.vignetting.has_value();
        }
        return false;
    };

    const std::array<std::pair<uint32, uint64>, 3> lists{{{raw.fOpcodeList1Count, raw.fOpcodeList1Offset},
        {raw.fOpcodeList2Count, raw.fOpcodeList2Offset}, {raw.fOpcodeList3Count, raw.fOpcodeList3Offset}}};
    for (int stage = 1; stage <= 3; ++stage)
    {
        const auto [bytes, offset] = lists[size_t(stage - 1)];
        if (bytes == 0)
            continue;
        dng_opcode_list opcodes{uint32(stage)};
        opcodes.Parse(host, stream, bytes, offset);
        bool has_newer_warp = false; // the opcode after it is for programs that do not know this one
        for (uint32 i = 0; i < opcodes.Count(); ++i)
        {
            const dng_opcode & opcode = opcodes.Entry(i);
            if (has_newer_warp && (opcode.OpcodeID() == dngOpcode_WarpRectilinear || opcode.OpcodeID() == dngOpcode_WarpFisheye))
                continue;
            const bool is_applied = apply(opcode, stage);
            has_newer_warp = is_applied && opcode.Optional() && opcode.OpcodeID() == dngOpcode_WarpRectilinear2;
            if (!is_applied && !opcode.Optional())
                report(nameOf(opcode));
        }
    }
    result.gains = gains.result();
    if (gains.hasDifferentGreens())
        report("GainMap");
    return result;
}
}
