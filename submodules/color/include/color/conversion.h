#pragma once

#include <Eigen/Dense>

namespace color
{
const Eigen::Vector2f D50_white_xy(0.3457f, 0.3585f);

Eigen::Vector2f XYZ2xy(const Eigen::Vector3f & XYZ);
Eigen::Vector3f xy2XYZ(const Eigen::Vector2f & xy);

Eigen::Vector3f rgb2hsv(const Eigen::Vector3f & rgb);
Eigen::Vector3f hsv2rgb(const Eigen::Vector3f & hsv);

/// pcs - d50 white color soace
/// create transformation matrix T_Matrix_PCS, transform color by the given matrix from D50 white 
Eigen::Matrix3f T_Matrix_PCS(const Eigen::Matrix3f & T_color_mat);


/// transform colorXYZ source white to colorXYZ destination white
Eigen::Matrix3f BradfordCromaticAdaptationMatrix(
    const Eigen::Vector3f & C_source_WXYZ,
    const Eigen::Vector3f & C_destination_WXYZ);

Eigen::Vector2f CCT2xy(float color_temperature);
float xy2CCT(const Eigen::Vector2f & xy); ///color correlation temperature

///find scaling coefficient like alfa * T_M1 + (1-alfa) * T_M2
float findLinearInterpolationCoefficient(
    const float calibColortemp1,
    const float calibColortemp2,
    const float userColortemp
);

Eigen::Vector2f cameraNeutralToXy(
    const Eigen::Vector3f & camera_neutral,
    const Eigen::Matrix3f & T_ColorMatrix1,
    const Eigen::Matrix3f & T_ColorMatrix2,
    const float calibColortemp1,
    const float calibColortemp2);
}
