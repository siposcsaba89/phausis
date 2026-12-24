#include "look_problem.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <utility>
#include <color/srgb.h>
#include "statistics.h"

namespace lookfit
{
namespace
{
const double STAGE_PULL = 0.3;
/// Towards the first curve. It decides only where no sample is, and brings back steps of nearly nothing, which have no
/// derivative.
const double CURVE_PULL = 1e-3;

const int MATRIX_VALUES = 6;
const int CURVE_VALUES = ToneCurve::KNOTS - 1;
const int STAGE_VALUES = 4 + ColourStage::KNOTS;
const int OTHER_COLUMN[3][2]{{1, 2}, {0, 2}, {0, 1}};

double luminance(const Eigen::Vector3d & rgb)
{
    return 0.25 * rgb[0] + 0.5 * rgb[1] + 0.25 * rgb[2];
}

double softplus(double v)
{
    return v > 30.0 ? v : std::log1p(std::exp(v));
}

/// Median picture brightness for the median raw brightness.
double brightness(std::span<const LookProblem::Pixel> pixels)
{
    std::vector<double> camera, picture;
    for (const LookProblem::Pixel & pixel : pixels)
    {
        camera.push_back(luminance(pixel.camera));
        picture.push_back(color::srgbDecode(float(luminance(pixel.picture))));
    }
    return median(std::move(picture)) / std::max(median(std::move(camera)), 1e-6);
}
}

LookProblem::LookProblem(std::vector<Pixel> pixels, int scenes, double pull) :
    m_pixels(std::move(pixels)), m_scenes(scenes), m_pull(pull * pull * 3.0 * double(m_pixels.size()) / scenes),
    m_start(makeStart())
{
}

int LookProblem::stageBegin() const
{
    return MATRIX_VALUES + CURVE_VALUES + m_scenes - 1;
}

Eigen::VectorXd LookProblem::makeStart() const
{
    Eigen::VectorXd parameters = Eigen::VectorXd::Zero(stageBegin());
    const double overall = brightness(m_pixels);
    // Goes on rising above white.
    const auto encoded = [&](int knot) { return std::pow(ToneCurve::knots()[knot] * overall, 1.0 / 2.2); };
    for (int i = 0; i < CURVE_VALUES; ++i)
        parameters[MATRIX_VALUES + i] = std::log(std::expm1(encoded(i + 1) - encoded(i)));

    std::vector<double> scenes;
    for (auto begin = m_pixels.begin(); begin != m_pixels.end();)
    {
        const auto end = std::find_if(begin, m_pixels.end(), [&](const Pixel & p) { return p.scene != begin->scene; });
        scenes.push_back(std::max(brightness({begin, end}), 1e-6));
        begin = end;
    }
    for (int i = 1; i < m_scenes; ++i)
        parameters[MATRIX_VALUES + CURVE_VALUES + i - 1] = std::log(scenes[i] / scenes[0]);
    return parameters;
}

Eigen::VectorXd LookProblem::withStage(const Eigen::VectorXd & parameters) const
{
    Eigen::VectorXd result = Eigen::VectorXd::Zero(parameters.size() + STAGE_VALUES);
    result.head(parameters.size()) = parameters;
    return result;
}

FittedLook LookProblem::lookOf(const Eigen::VectorXd & parameters) const
{
    Eigen::Matrix3d matrix;
    for (int row = 0; row < 3; ++row)
    {
        const double a = parameters[row * 2], b = parameters[row * 2 + 1];
        matrix(row, OTHER_COLUMN[row][0]) = a;
        matrix(row, OTHER_COLUMN[row][1]) = b;
        matrix(row, row) = 1.0 - a - b;
    }
    ToneCurve::Values curve;
    curve[0] = 0.0;
    for (int i = 0; i < CURVE_VALUES; ++i)
        curve[i + 1] = curve[i] + softplus(parameters[MATRIX_VALUES + i]);
    std::vector<double> gains{1.0};
    for (int i = 1; i < m_scenes; ++i)
        gains.push_back(std::exp(parameters[MATRIX_VALUES + CURVE_VALUES + i - 1]));

    FittedLook look{{matrix, ToneCurve(curve), std::nullopt}, std::move(gains)};
    if (parameters.size() > stageBegin())
    {
        const auto values = parameters.tail<STAGE_VALUES>();
        ColourStage & stage = look.model.stage.emplace();
        stage.chroma << 1.0 + values[0], values[1], values[2], 1.0 + values[3];
        stage.log_saturation = values.tail<ColourStage::KNOTS>();
    }
    return look;
}

template <bool HAS_STAGE>
double LookProblem::addPixels(const FittedLook & look, NormalEquations * sums) const
{
    constexpr int COLUMNS = MATRIX_VALUES + 1 + 6 + (HAS_STAGE ? 6 : 0);
    const int gains_begin = MATRIX_VALUES + ToneCurve::KNOTS;
    const int stage_begin = gains_begin + m_scenes;
    const Eigen::Matrix<double, 3, 2> to_display = ColourStage::toDisplay();
    const Eigen::Vector3d & luma_weights = ColourStage::LUMA;
    Eigen::Matrix<double, 2, 3> to_colour;
    to_colour << -luma_weights[0], -luma_weights[1], 1.0 - luma_weights[2],
                 1.0 - luma_weights[0], -luma_weights[1], -luma_weights[2];

    double cost = 0.0;
    for (const Pixel & pixel : m_pixels)
    {
        const double gain = look.gains[pixel.scene];
        const Eigen::Vector3d linear = gain * (look.model.matrix * pixel.camera);
        ToneCurve::Place places[3];
        Eigen::Vector3d display;
        for (int c = 0; c < 3; ++c)
        {
            places[c] = look.model.curve.place(linear[c]);
            display[c] = look.model.curve.at(places[c]);
        }

        Eigen::Vector3d shown = display;
        double luma = 0.0, saturation = 1.0;
        ToneCurve::Place luma_place{};
        Eigen::Vector2d colour, change;
        if constexpr (HAS_STAGE)
        {
            luma = luma_weights.dot(display);
            luma_place = look.model.stage->place(luma);
            saturation = look.model.stage->saturation(luma_place);
            colour = to_colour * display;
            change = saturation * (look.model.stage->chroma * colour);
            shown = Eigen::Vector3d::Constant(luma) + to_display * change;
        }
        const Eigen::Vector3d residual = shown - pixel.picture;
        for (double r : residual)
            cost += LOSS.cost(r);
        if (!sums)
            continue;

        Eigen::Matrix3d by_display = Eigen::Matrix3d::Identity();
        if constexpr (HAS_STAGE)
            by_display = Eigen::Vector3d::Ones() * luma_weights.transpose() +
                to_display * (luma_place.slope * change * luma_weights.transpose() +
                    saturation * look.model.stage->chroma * to_colour);

        Eigen::Matrix<double, 3, COLUMNS> rows;
        int columns[COLUMNS];
        int at = 0;
        const auto add = [&](int column, const Eigen::Vector3d & derivative) {
            rows.col(at) = derivative;
            columns[at++] = column;
        };
        Eigen::Vector3d by_gain = Eigen::Vector3d::Zero();
        for (int c = 0; c < 3; ++c)
        {
            const Eigen::Vector3d by_linear = by_display.col(c) * places[c].slope;
            for (int i = 0; i < 2; ++i)
                add(c * 2 + i, by_linear * (gain * (pixel.camera[OTHER_COLUMN[c][i]] - pixel.camera[c])));
            add(MATRIX_VALUES + places[c].knot, by_display.col(c) * (1.0 - places[c].part));
            add(MATRIX_VALUES + places[c].knot + 1, by_display.col(c) * places[c].part);
            by_gain += by_linear * linear[c];
        }
        add(gains_begin + pixel.scene, by_gain);
        if constexpr (HAS_STAGE)
        {
            for (int i = 0; i < 4; ++i)
                add(stage_begin + i, to_display.col(i / 2) * (saturation * colour[i % 2]));
            const Eigen::Vector3d by_saturation = to_display * change;
            add(stage_begin + 4 + luma_place.knot, by_saturation * (1.0 - luma_place.part));
            add(stage_begin + 5 + luma_place.knot, by_saturation * luma_place.part);
        }

        const Eigen::Vector3d gradient_weights = residual.unaryExpr([](double r) { return LOSS.gradientWeight(r); });
        const Eigen::Vector3d hessian_weights = gradient_weights.array().cube();
        const Eigen::Matrix<double, COLUMNS, 1> gradient = rows.transpose() * gradient_weights.cwiseProduct(residual);
        const Eigen::Matrix<double, COLUMNS, COLUMNS> hessian = rows.transpose() * hessian_weights.asDiagonal() * rows;
        for (int a = 0; a < COLUMNS; ++a)
        {
            sums->gradient[columns[a]] += gradient[a];
            for (int b = 0; b < COLUMNS; ++b)
                sums->hessian(columns[b], columns[a]) += hessian(b, a);
        }
    }
    return cost;
}

Eigen::MatrixXd LookProblem::inner(const Eigen::VectorXd & parameters) const
{
    const int stage = int(parameters.size()) - stageBegin();
    const int knots_begin = MATRIX_VALUES, gains_begin = knots_begin + ToneCurve::KNOTS;
    Eigen::MatrixXd result = Eigen::MatrixXd::Zero(gains_begin + m_scenes + stage, parameters.size());
    result.topLeftCorner<MATRIX_VALUES, MATRIX_VALUES>().setIdentity();
    for (int i = 0; i < CURVE_VALUES; ++i)
        result.col(MATRIX_VALUES + i).segment(knots_begin + i + 1, CURVE_VALUES - i).setConstant(
            1.0 / (1.0 + std::exp(-parameters[MATRIX_VALUES + i])));
    const int others = m_scenes - 1 + stage;
    result.bottomRightCorner(others, others).setIdentity();
    return result;
}

/// The strength of the colour is in the chroma matrix and in the saturation, so the latter is kept smooth and near 1.
double LookProblem::addStagePenalty(const Eigen::VectorXd & parameters, NormalEquations * equations) const
{
    const int begin = stageBegin() + 4;
    double cost = 0.0;
    const auto add = [&](const Eigen::Matrix<double, ColourStage::KNOTS, 1> & row) {
        const double residual = row.dot(parameters.tail<ColourStage::KNOTS>());
        cost += LOSS.cost(residual);
        if (!equations)
            return;
        equations->gradient.segment<ColourStage::KNOTS>(begin) += LOSS.gradientWeight(residual) * residual * row;
        equations->hessian.block<ColourStage::KNOTS, ColourStage::KNOTS>(begin, begin) +=
            LOSS.hessianWeight(residual) * row * row.transpose();
    };
    for (int i = 0; i + 1 < ColourStage::KNOTS; ++i)
        add(STAGE_PULL * (Eigen::Matrix<double, ColourStage::KNOTS, 1>::Unit(i + 1) -
            Eigen::Matrix<double, ColourStage::KNOTS, 1>::Unit(i)));
    add(Eigen::Matrix<double, ColourStage::KNOTS, 1>::Constant(STAGE_PULL / ColourStage::KNOTS));
    return cost;
}

double LookProblem::cost(const Eigen::VectorXd & parameters, NormalEquations * equations) const
{
    const FittedLook look = lookOf(parameters);
    const auto add = [&](NormalEquations * sums) {
        return look.model.stage ? addPixels<true>(look, sums) : addPixels<false>(look, sums);
    };
    const Eigen::VectorXd bend = parameters.segment<CURVE_VALUES>(MATRIX_VALUES) - m_start.segment<CURVE_VALUES>(MATRIX_VALUES);
    double cost = 0.0;
    if (equations)
    {
        const Eigen::MatrixXd to_sums = inner(parameters);
        NormalEquations sums{Eigen::MatrixXd::Zero(to_sums.rows(), to_sums.rows()), Eigen::VectorXd::Zero(to_sums.rows())};
        cost = add(&sums);
        equations->gradient = to_sums.transpose() * sums.gradient;
        equations->hessian = to_sums.transpose() * sums.hessian * to_sums;
        equations->gradient.head<MATRIX_VALUES>() += m_pull * parameters.head<MATRIX_VALUES>();
        equations->hessian.diagonal().head<MATRIX_VALUES>().array() += m_pull;
        equations->gradient.segment<CURVE_VALUES>(MATRIX_VALUES) += CURVE_PULL * bend;
        equations->hessian.diagonal().segment<CURVE_VALUES>(MATRIX_VALUES).array() += CURVE_PULL;
    }
    else
        cost = add(nullptr);
    cost += 0.5 * m_pull * parameters.head<MATRIX_VALUES>().squaredNorm() + 0.5 * CURVE_PULL * bend.squaredNorm();
    return look.model.stage ? cost + addStagePenalty(parameters, equations) : cost;
}
}
