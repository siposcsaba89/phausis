#pragma once

#include <atomic>
#include <functional>
#include <Eigen/Dense>

namespace lookfit
{
/// Counts small errors squared and large ones only linearly. The same as "soft_l1" of scipy.
struct SoftL1
{
    double scale;

    double cost(double residual) const;
    double gradientWeight(double residual) const;
    double hessianWeight(double residual) const;
};

/// Derivatives of the cost, the second ones without the curvature of the model.
struct NormalEquations
{
    Eigen::MatrixXd hessian;
    Eigen::VectorXd gradient;
};

/// Returns the cost, and fills the equations unless they are null.
using CostFunction = std::function<double(const Eigen::VectorXd & parameters, NormalEquations * equations)>;

/// Levenberg-Marquardt. Returns the best parameters found so far when it is stopped.
Eigen::VectorXd minimise(const CostFunction & cost, Eigen::VectorXd start, int max_steps, const std::atomic<bool> & stop);

/// For a function of one value with one deep valley: looks at some values and refines the best one.
double minimiseOnInterval(const std::function<double(double)> & cost, double low, double high, double tolerance);
}
