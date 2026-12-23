#pragma once

#include <gtest/gtest.h>
#include <Eigen/Dense>
#include <color/camera_look.h>

template <typename A, typename B>
void expectNear(const Eigen::MatrixBase<A> & a, const Eigen::MatrixBase<B> & b, float tolerance)
{
    EXPECT_LE((a - b).cwiseAbs().maxCoeff(), tolerance) << "got\n" << a << "\nexpected\n" << b;
}

/// A camera whose white-balanced colours are linear sRGB.
inline color::CameraProfile srgbCamera(const Eigen::Vector3f & warm_neutral, const Eigen::Vector3f & daylight_neutral)
{
    color::CameraProfile profile;
    const Eigen::Matrix3f forward = color::forwardMatrixFromSrgb(Eigen::Matrix3f::Identity());
    profile.calibration_temperatures = {3000.0f, 6500.0f};
    profile.T_ColorMatrices = {color::colorMatrixFromForward(forward, 3000.0f, warm_neutral),
                               color::colorMatrixFromForward(forward, 6500.0f, daylight_neutral)};
    profile.T_ForwardMatrices = {forward, forward};
    profile.T_CameraCalibrations = {Eigen::Matrix3f::Identity(), Eigen::Matrix3f::Identity()};
    profile.T_AB = Eigen::Matrix3f::Identity();
    profile.total_baseline_exposure = 0.0f;
    return profile;
}
