#pragma once

#include <vector>
#include <Eigen/Dense>
#include "look_fit.h"
#include "solver.h"

namespace lookfit
{
/// The solver sees the parameters as one vector: matrix, curve steps, gains without that of the first scene, stage.
/// The derivatives are summed for the knots of the curve and all gains, where each pixel has only a few of them.
class LookProblem
{
public:
    static constexpr SoftL1 LOSS{0.02};

    struct Pixel
    {
        Eigen::Vector3d camera;
        Eigen::Vector3d picture;
        int scene;
    };

    /// The pixels are sorted by scene. A pull above 0 keeps the matrix near identity.
    LookProblem(std::vector<Pixel> pixels, int scenes, double pull);

    const Eigen::VectorXd & start() const { return m_start; }
    /// Takes the result of a fit without the stage over.
    Eigen::VectorXd withStage(const Eigen::VectorXd & parameters) const;
    FittedLook lookOf(const Eigen::VectorXd & parameters) const;
    double cost(const Eigen::VectorXd & parameters, NormalEquations * equations) const;
private:
    Eigen::VectorXd makeStart() const;
    template <bool HAS_STAGE>
    double addPixels(const FittedLook & look, NormalEquations * sums) const;
    double addStagePenalty(const Eigen::VectorXd & parameters, NormalEquations * equations) const;
    /// Derivatives of the summed values with respect to the parameters.
    Eigen::MatrixXd inner(const Eigen::VectorXd & parameters) const;

    int stageBegin() const;

    std::vector<Pixel> m_pixels;
    int m_scenes;
    double m_pull;
    Eigen::VectorXd m_start;
};
}
