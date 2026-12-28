#include <noise_bands.h>

#include <bit>
#include <cmath>
#include <numbers>

namespace render
{
Plane smoothed(const Plane & input, int32_t step)
{
    const std::array<float, 3> weights{0.375f, 0.25f, 0.0625f};
    const auto mirrored = [](Eigen::Index i, Eigen::Index n) { return i < 0 ? -i : i >= n ? 2 * (n - 1) - i : i; };
    const Eigen::Index rows = input.rows(), columns = input.cols();
    Plane between = input * weights[0];
    for (Eigen::Index y = 0; y < rows; ++y)
        for (int32_t i = 1; i <= 2; ++i)
            between.row(y) += weights[size_t(i)] * (input.row(mirrored(y - i * step, rows)) + input.row(mirrored(y + i * step, rows)));
    Plane output = between * weights[0];
    for (int32_t i = 1; i <= 2; ++i)
    {
        const Eigen::Index far = i * step, inner = columns - 2 * far;
        output.middleCols(far, inner) += weights[size_t(i)] * (between.leftCols(inner) + between.rightCols(inner));
        for (Eigen::Index x = 0; x < far; ++x)
            for (const Eigen::Index place : {x, columns - 1 - x})
                output.col(place) += weights[size_t(i)] * (between.col(mirrored(place - far, columns)) + between.col(mirrored(place + far, columns)));
    }
    return output;
}

float varianceOf(const Plane & plane)
{
    const float mean = plane.mean();
    return (plane - mean).square().mean();
}

std::array<float, 4> fitVariance(const PatchColours & colours, const PatchVariances & variances)
{
    const Eigen::Matrix<double, 8, 4> scaled = variances.cwiseInverse().asDiagonal() * colours;
    const Eigen::Matrix<double, 8, 1> ones = Eigen::Matrix<double, 8, 1>::Ones();
    double best_error = ones.squaredNorm();
    Eigen::Vector4d best = Eigen::Vector4d::Zero();
    for (int used = 1; used < 16; ++used)
    {
        Eigen::Matrix<double, 8, Eigen::Dynamic> part(8, std::popcount(unsigned(used)));
        for (int i = 0, column = 0; i < 4; ++i)
            if (used & (1 << i))
                part.col(column++) = scaled.col(i);
        const Eigen::VectorXd solution = part.colPivHouseholderQr().solve(ones);
        const double error = (part * solution - ones).squaredNorm();
        if (solution.minCoeff() < 0.0 || error >= best_error)
            continue;
        best_error = error;
        best.setZero();
        for (int i = 0, column = 0; i < 4; ++i)
            if (used & (1 << i))
                best[i] = solution[column++];
    }
    return {float(best[0]), float(best[1]), float(best[2]), float(best[3])};
}

cvl::DetailNoise::Coefficients blockVariance(const Plane & plane)
{
    Eigen::Matrix<float, 8, 8> transform;
    for (int frequency = 0; frequency < 8; ++frequency)
        for (int x = 0; x < 8; ++x)
            transform(frequency, x) = std::sqrt(frequency == 0 ? 0.125f : 0.25f) *
                std::cos(float(2 * x + 1) * float(frequency) * std::numbers::pi_v<float> / 16.0f);
    const float mean = plane.mean();
    Eigen::Array<float, 8, 8> sum = Eigen::Array<float, 8, 8>::Zero();
    int count = 0;
    for (const int top : {0, 3})
        for (const int left : {0, 5})
            for (Eigen::Index y = top; y + 8 <= plane.rows(); y += 8)
                for (Eigen::Index x = left; x + 8 <= plane.cols(); x += 8, ++count)
                {
                    const Eigen::Matrix<float, 8, 8> block = (plane.block<8, 8>(y, x) - mean).matrix();
                    sum += (transform * block * transform.transpose()).array().square();
                }
    cvl::DetailNoise::Coefficients result;
    for (int horizontal = 0; horizontal < 8; ++horizontal)
        for (int vertical = 0; vertical < 8; ++vertical)
            result[size_t(horizontal * 8 + vertical)] = sum(vertical, horizontal) / float(count);
    return result;
}

Plane halved(const Plane & plane)
{
    Plane result(plane.rows() / 2, plane.cols() / 2);
    for (Eigen::Index y = 0; y < result.rows(); ++y)
        for (Eigen::Index x = 0; x < result.cols(); ++x)
            result(y, x) = plane.block<2, 2>(2 * y, 2 * x).mean();
    return result;
}
}
