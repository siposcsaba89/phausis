#pragma once

#include <array>
#include <Eigen/Dense>
#include <CVLight/detail.h>

namespace render
{
/// Measures the noise of flat areas in the bands that cvl::Detail works with.
using Plane = Eigen::Array<float, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>;
using PatchColours = Eigen::Matrix<double, 8, 4>; /// red, green, blue and 1
using PatchVariances = Eigen::Matrix<double, 8, 1>;

/// One level of the wavelet.
Plane smoothed(const Plane & input, int32_t step);
float varianceOf(const Plane & plane);
/// Least squares of the relative errors, without negative results.
std::array<float, 4> fitVariance(const PatchColours & colours, const PatchVariances & variances);
cvl::DetailNoise::Coefficients blockVariance(const Plane & plane);
Plane halved(const Plane & plane);
}
