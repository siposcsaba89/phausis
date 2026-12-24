#include "look_model.h"

#include <algorithm>
#include <cmath>

namespace lookfit
{
namespace
{
const double FIRST_KNOT = 1e-3;
const double LAST_KNOT = 4.0;
const int CURVE_POINTS = 98;

std::array<double, ToneCurve::KNOTS> makeKnots()
{
    std::array<double, ToneCurve::KNOTS> knots{};
    for (int i = 1; i < ToneCurve::KNOTS; ++i)
        knots[i] = FIRST_KNOT * std::pow(LAST_KNOT / FIRST_KNOT, (i - 1) / (ToneCurve::KNOTS - 2.0));
    return knots;
}

template <size_t N, typename Values>
ToneCurve::Place findPlace(const std::array<double, N> & knots, const Values & values, double x)
{
    if (!(x > knots.front()))
        return {0, 0.0, 0.0};
    if (x >= knots.back())
        return {int(N) - 2, 1.0, 0.0};
    const int knot = int(std::ranges::upper_bound(knots, x) - knots.begin()) - 1;
    const double width = knots[knot + 1] - knots[knot];
    return {knot, (x - knots[knot]) / width, (values[knot + 1] - values[knot]) / width};
}
}

const std::array<double, ToneCurve::KNOTS> & ToneCurve::knots()
{
    static const std::array<double, KNOTS> KNOT_POSITIONS = makeKnots();
    return KNOT_POSITIONS;
}

ToneCurve::Place ToneCurve::place(double x) const
{
    return findPlace(knots(), m_values, x);
}

double ToneCurve::at(const Place & place) const
{
    return m_values[place.knot] * (1.0 - place.part) + m_values[place.knot + 1] * place.part;
}

const Eigen::Vector3d ColourStage::LUMA(0.299, 0.587, 0.114);
const std::array<double, ColourStage::KNOTS> ColourStage::LUMA_KNOTS{0.0, 0.15, 0.35, 0.55, 0.75, 1.0};

ToneCurve::Place ColourStage::place(double luma) const
{
    return findPlace(LUMA_KNOTS, log_saturation, luma);
}

double ColourStage::saturation(const ToneCurve::Place & place) const
{
    return std::exp(log_saturation[place.knot] * (1.0 - place.part) + log_saturation[place.knot + 1] * place.part);
}

Eigen::Matrix<double, 3, 2> ColourStage::toDisplay()
{
    Eigen::Matrix<double, 3, 2> m;
    m << 0.0, 1.0,
         -LUMA[2] / LUMA[1], -LUMA[0] / LUMA[1],
         1.0, 0.0;
    return m;
}

Eigen::Vector3d ColourStage::operator()(const Eigen::Vector3d & display) const
{
    const double luma = LUMA.dot(display);
    const Eigen::Vector2d colour(display[2] - luma, display[0] - luma);
    return Eigen::Vector3d::Constant(luma) + toDisplay() * (saturation(place(luma)) * (chroma * colour));
}

Eigen::Vector3d LookModel::operator()(const Eigen::Vector3d & camera, double gain) const
{
    Eigen::Vector3d display = gain * (matrix * camera);
    for (double & value : display)
        value = curve(value);
    return stage ? (*stage)(display) : display;
}

color::CameraLookData toLookData(const LookModel & model, double gain, double brightest)
{
    std::vector<double> x(CURVE_POINTS), y(CURVE_POINTS);
    for (int i = 1; i < CURVE_POINTS; ++i)
        x[i] = std::pow(10.0, -4.0 * (CURVE_POINTS - 1 - i) / (CURVE_POINTS - 2.0));
    for (int i = 0; i < CURVE_POINTS; ++i)
        y[i] = std::max(i > 0 ? y[i - 1] : 0.0, std::clamp(model.curve(x[i] * gain), 0.0, 1.0));

    const int found = int(std::ranges::lower_bound(x, std::min(brightest, 0.9)) - x.begin());
    const int last = std::clamp(found, 8, CURVE_POINTS - 2);
    if (const double end = y[last]; end < 1.0)
    {
        const double slope = (end - y[last - 8]) / (x[last] - x[last - 8]);
        const double power = std::clamp(slope * (1.0 - x[last]) / (1.0 - end), 1.0, 8.0);
        for (int i = last; i < CURVE_POINTS; ++i)
            y[i] = 1.0 - (1.0 - end) * std::pow((1.0 - x[i]) / (1.0 - x[last]), power);
    }

    color::CameraLookData data;
    data.camera_to_srgb = model.matrix.cast<float>();
    data.curve_x.assign(x.begin(), x.end());
    data.curve_y.assign(y.begin(), y.end());
    if (model.stage)
    {
        auto & stage = data.colour_stage.emplace();
        for (int i = 0; i < 3; ++i)
            stage.luma_weights[i] = float(ColourStage::LUMA[i]);
        for (int i = 0; i < 4; ++i)
            stage.chroma_matrix[i] = float(model.stage->chroma(i / 2, i % 2));
        for (int i = 0; i < ColourStage::KNOTS; ++i)
        {
            stage.saturation_luma[i] = float(ColourStage::LUMA_KNOTS[i]);
            stage.saturation_gain[i] = float(std::exp(model.stage->log_saturation[i]));
        }
    }
    return data;
}
}
