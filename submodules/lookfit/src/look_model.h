#pragma once

#include <array>
#include <optional>
#include <span>
#include <vector>
#include <Eigen/Dense>
#include <color/camera_look.h>

namespace lookfit
{
/// Linear sRGB with exposure to display value, straight between fixed knots.
class ToneCurve
{
public:
    static constexpr int KNOTS = 32;
    using Values = Eigen::Matrix<double, KNOTS, 1>;

    struct Place
    {
        int knot; /// the value is between this one and the next
        double part;
        double slope;
    };

    static const std::array<double, KNOTS> & knots();

    explicit ToneCurve(const Values & values) : m_values(values) {}
    Place place(double x) const;
    double at(const Place & place) const;
    double operator()(double x) const { return at(place(x)); }
private:
    Values m_values;
};

/// Colour change after the curve, on display values. Keeps the luma. The model is in tools/profile_fit/colour_stage.py.
struct ColourStage
{
    static constexpr int KNOTS = color::CameraLook::SATURATION_KNOTS;
    static const Eigen::Vector3d LUMA;
    static const std::array<double, KNOTS> LUMA_KNOTS;

    Eigen::Matrix2d chroma = Eigen::Matrix2d::Identity();
    Eigen::Matrix<double, KNOTS, 1> log_saturation = Eigen::Matrix<double, KNOTS, 1>::Zero();

    /// Knot, part of the way to the next one, and slope of the logarithm of the saturation.
    ToneCurve::Place place(double luma) const;
    double saturation(const ToneCurve::Place & place) const;
    /// From the change of Cb and Cr to that of red, green and blue.
    static Eigen::Matrix<double, 3, 2> toDisplay();
    Eigen::Vector3d operator()(const Eigen::Vector3d & display) const;
};

/// White-balanced camera colour to the display value in the picture of the camera.
struct LookModel
{
    Eigen::Matrix3d matrix;
    ToneCurve curve;
    std::optional<ColourStage> stage;

    Eigen::Vector3d operator()(const Eigen::Vector3d & camera, double gain) const;
};

/// The brightest value is about where the sensor clips. The fit knows nothing above it, so the curve goes on to white.
color::CameraLookData toLookData(const LookModel & model, double gain, double brightest);
}
