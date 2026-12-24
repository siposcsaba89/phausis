#include <array>
#include <cmath>
#include <gtest/gtest.h>
#include "solver.h"

using namespace lookfit;

namespace
{
const std::atomic<bool> NEVER{false};
}

TEST(Solver, AgreesWithScipyOnAStoredCase)
{
    const std::array<double, 12> values{2.9, 2.076, 1.523, 2.153, 0.905, 0.768, 0.627, 0.552, -0.198, 0.468, 0.446, 0.431};
    const SoftL1 loss{0.02};
    const CostFunction cost = [&](const Eigen::VectorXd & p, NormalEquations * equations) {
        double sum = 0.0;
        if (equations)
            *equations = {Eigen::MatrixXd::Zero(3, 3), Eigen::VectorXd::Zero(3)};
        for (size_t i = 0; i < values.size(); ++i)
        {
            const double x = 0.5 * double(i), power = std::exp(-p[1] * x);
            const double residual = p[0] * power + p[2] - values[i];
            sum += loss.cost(residual);
            if (!equations)
                continue;
            const Eigen::Vector3d row(power, -p[0] * x * power, 1.0);
            equations->gradient += loss.gradientWeight(residual) * residual * row;
            equations->hessian += loss.hessianWeight(residual) * row * row.transpose();
        }
        return sum;
    };
    const Eigen::VectorXd result = minimise(cost, Eigen::Vector3d(1.0, 1.0, 0.0), 200, NEVER);
    EXPECT_NEAR(result[0], 2.5035508, 1e-4);
    EXPECT_NEAR(result[1], 0.7834352, 1e-4);
    EXPECT_NEAR(result[2], 0.3918948, 1e-4);
    EXPECT_NEAR(cost(result, nullptr), 0.0333486, 1e-6);
}

TEST(Solver, FindsTheDeepValleyOfAnInterval)
{
    const auto cost = [](double x) { return std::cos(3.0 * x) + 0.1 * (x - 1.2) * (x - 1.2); };
    EXPECT_NEAR(minimiseOnInterval(cost, -4.0, 4.0, 1e-7), 1.0506, 1e-3);
}
