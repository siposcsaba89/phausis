#include "solver.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lookfit
{
namespace
{
const double SMALL_IMPROVEMENT = 1e-8;
const double FIRST_DAMPING = 0.1;
const double MAX_DAMPING = 1e12;
const int FIRST_LOOKS = 24;
}

double SoftL1::cost(double residual) const
{
    const double r = residual / scale;
    return scale * scale * (std::sqrt(1.0 + r * r) - 1.0);
}

double SoftL1::gradientWeight(double residual) const
{
    const double r = residual / scale;
    return 1.0 / std::sqrt(1.0 + r * r);
}

double SoftL1::hessianWeight(double residual) const
{
    const double weight = gradientWeight(residual);
    return weight * weight * weight;
}

Eigen::VectorXd minimise(const CostFunction & cost, Eigen::VectorXd start, int max_steps, const std::atomic<bool> & stop)
{
    Eigen::VectorXd best = std::move(start);
    NormalEquations equations;
    double best_cost = cost(best, &equations);
    double damping = FIRST_DAMPING, growth = 2.0;
    for (int step = 0; step < max_steps && damping < MAX_DAMPING && !stop; ++step)
    {
        const Eigen::VectorXd diagonal = equations.hessian.diagonal();
        const Eigen::VectorXd scale = diagonal.cwiseMax(1e-12 * diagonal.maxCoeff() + 1e-300);
        Eigen::MatrixXd damped = equations.hessian;
        damped.diagonal() += damping * scale;
        const Eigen::VectorXd change = damped.ldlt().solve(-equations.gradient);
        const double expected = 0.5 * change.dot(damping * scale.cwiseProduct(change) - equations.gradient);
        const Eigen::VectorXd candidate = best + change;
        const double candidate_cost = change.allFinite() ? cost(candidate, nullptr) : best_cost;
        if (!(candidate_cost < best_cost))
        {
            if (expected < SMALL_IMPROVEMENT * best_cost)
                break;
            damping *= growth;
            growth *= 2.0;
            continue;
        }
        const double improvement = best_cost - candidate_cost;
        best = candidate;
        if (improvement < SMALL_IMPROVEMENT * best_cost && expected < SMALL_IMPROVEMENT * best_cost)
            break;
        best_cost = cost(best, &equations);
        damping *= std::max(1.0 / 3.0, 1.0 - std::pow(2.0 * improvement / expected - 1.0, 3.0));
        growth = 2.0;
    }
    return best;
}

double minimiseOnInterval(const std::function<double(double)> & cost, double low, double high, double tolerance)
{
    const double width = (high - low) / FIRST_LOOKS;
    double middle = low, lowest = cost(low);
    for (int i = 1; i <= FIRST_LOOKS; ++i)
        if (const double value = cost(low + i * width); value < lowest)
        {
            lowest = value;
            middle = low + i * width;
        }
    double a = std::max(low, middle - width), b = std::min(high, middle + width);
    const double part = std::numbers::phi - 1.0;
    double left = b - part * (b - a), right = a + part * (b - a);
    double left_cost = cost(left), right_cost = cost(right);
    while (b - a > tolerance)
    {
        if (left_cost < right_cost)
        {
            b = right;
            right = left;
            right_cost = left_cost;
            left = b - part * (b - a);
            left_cost = cost(left);
        }
        else
        {
            a = left;
            left = right;
            left_cost = right_cost;
            right = a + part * (b - a);
            right_cost = cost(right);
        }
    }
    return (a + b) / 2.0;
}
}
