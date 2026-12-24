#include "logic/screen_matrix.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <Eigen/Dense>
#include <rawio/icc_reader.h>

namespace desktop
{
namespace
{
constexpr std::string_view CHOICES[] = {"automatic", "standard", "wide"}; /// in the order of ScreenChoice
constexpr float WIDE_AREA = 1.15f; /// times the one of sRGB
constexpr float WHITE_LIMIT = 0.02f;
constexpr float RED_LIMIT = 0.1f, GREEN_LIMIT = 0.27f, BLUE_LIMIT = 0.08f; /// from sRGB. Rec. 2020 is inside
constexpr float SAME = 0.005f;

float distance(model::Point a, model::Point b)
{
    return std::hypot(a.x - b.x, a.y - b.y);
}

/// Damaged data gives other places, or no numbers at all.
bool isPossible(const Primaries & screen)
{
    return distance(screen.red, SRGB.red) < RED_LIMIT && distance(screen.green, SRGB.green) < GREEN_LIMIT &&
        distance(screen.blue, SRGB.blue) < BLUE_LIMIT;
}

float areaOf(const Primaries & screen)
{
    const auto & [red, green, blue, white] = screen;
    return std::abs((red.x - blue.x) * (green.y - blue.y) - (green.x - blue.x) * (red.y - blue.y)) / 2.0f;
}

bool isWide(const Primaries & screen)
{
    return isPossible(screen) && distance(screen.white, SRGB.white) < WHITE_LIMIT && areaOf(screen) >= WIDE_AREA * areaOf(SRGB);
}

Eigen::Vector3d toXyz(model::Point point)
{
    return {double(point.x) / point.y, 1.0, (1.0 - point.x - point.y) / point.y};
}

/// Adapted to D50 with the Bradford method, like the colours of a profile.
Eigen::Matrix3d toXyz(const Primaries & screen)
{
    Eigen::Matrix3d colours;
    colours << toXyz(screen.red), toXyz(screen.green), toXyz(screen.blue);
    const Eigen::Vector3d white = toXyz(screen.white);
    const Eigen::Vector3d amounts = colours.inverse() * white;
    Eigen::Matrix3d cones;
    cones << 0.8951, 0.2664, -0.1614, -0.7502, 1.7135, 0.0367, 0.0389, -0.0685, 1.0296;
    const Eigen::Vector3d scale = (cones * Eigen::Vector3d(0.96422, 1.0, 0.82521)).cwiseQuotient(cones * white);
    return cones.inverse() * scale.asDiagonal() * cones * colours * amounts.asDiagonal();
}

std::optional<ScreenMatrix> matrixFor(const Eigen::Matrix3d & screen_to_xyz)
{
    Eigen::Matrix3d matrix = screen_to_xyz.inverse() * toXyz(SRGB);
    for (int row = 0; row < 3; ++row)
        matrix.row(row) /= matrix.row(row).sum();
    if ((matrix - Eigen::Matrix3d::Identity()).cwiseAbs().maxCoeff() < SAME)
        return std::nullopt;
    ScreenMatrix result;
    Eigen::Map<Eigen::Matrix<float, 3, 3, Eigen::RowMajor>>(result.data()) = matrix.cast<float>();
    return result;
}

bool isPossible(const rawio::RgbProfile & profile)
{
    const auto point = [&](int colour) {
        const Eigen::Vector3f xyz = profile.to_xyz.col(colour);
        return model::Point{xyz.x() / xyz.sum(), xyz.y() / xyz.sum()};
    };
    return isPossible(Primaries{point(0), point(1), point(2), {}});
}
}

std::string_view nameOf(ScreenChoice choice)
{
    return CHOICES[size_t(choice)];
}

std::optional<ScreenChoice> findScreenChoice(std::string_view name)
{
    const auto found = std::ranges::find(CHOICES, name);
    return found == std::end(CHOICES) ? std::nullopt : std::optional(ScreenChoice(found - CHOICES));
}

std::optional<ScreenMatrix> matrixFor(const Primaries & screen)
{
    return matrixFor(toXyz(screen));
}

ScreenConversion chooseConversion(const ScreenColours & screen, ScreenChoice choice)
{
    if (screen.is_managed)
        return {ScreenSource::Managed, {}};
    if (choice == ScreenChoice::Standard)
        return {};
    if (choice == ScreenChoice::Automatic)
        // Windows also names its sRGB profile when none is assigned.
        if (const auto profile = rawio::parseRgbProfile(screen.profile); profile && !rawio::isSrgb(*profile) && isPossible(*profile))
            return {ScreenSource::Profile, matrixFor(profile->to_xyz.cast<double>())};
    if (screen.primaries && isWide(*screen.primaries))
        return {ScreenSource::OwnData, matrixFor(*screen.primaries)};
    if (choice == ScreenChoice::Wide)
        return {ScreenSource::Assumed, matrixFor(DISPLAY_P3)};
    return {};
}
}
