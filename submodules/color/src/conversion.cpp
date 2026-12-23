#include "color/conversion.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include "color/color_temperature.h"

namespace color
{

const static Eigen::Matrix3f Bradford_MA = (Eigen::Matrix3f() <<
                                            0.8951000f, 0.2664000f, -0.1614000f,
                                            -0.7502000f, 1.7135000f, 0.0367000f,
                                            0.0389000f, -0.0685000f, 1.0296000f).finished();
const static Eigen::Matrix3f Bradford_MA_inv = (Eigen::Matrix3f() <<
                                                0.9869929f, -0.1470543f, 0.1599627f,
                                                0.4323053f, 0.5183603f, 0.0492912f,
                                                -0.0085287f, 0.0400428f, 0.9684867f).finished();

Eigen::Vector2f XYZ2xy(const Eigen::Vector3f & XYZ)
{
    float sum = XYZ.sum();
    if (sum > 0.0f)
    {
        return Eigen::Vector2f(XYZ.x() / sum, XYZ.y() / sum);
    }
    else
        return Eigen::Vector2f(0.33242f, 0.34743f);

}

Eigen::Vector3f xy2XYZ(const Eigen::Vector2f & xy)
{
    float x = std::clamp(xy.x(), 0.000001f, 0.999999999f);
    float y = std::clamp(xy.y(), 0.000001f, 0.999999999f);

    if (x + y > 0.9999999f)
    {
        float scale = 0.9999999f / (x + y);
        x *= scale;
        y *= scale;
    }
    return Eigen::Vector3f(x / y, 1.0f, (1.0f - x - y) / y);
}

Eigen::Vector3f rgb2hsv(const Eigen::Vector3f & rgb)
{
    Eigen::Vector3f hsv;
    hsv.z() = std::max(rgb.x(), std::max(rgb.y(), rgb.z()));

    float gap = hsv.z() - std::min(rgb.x(), std::min(rgb.y(), rgb.z()));

    if (gap > 0.0f)
    {
        if (rgb.x() == hsv.z())
        {
            hsv.x() = (rgb.y() - rgb.z()) / gap;
            if (hsv.x() < 0.0f)
            {
                hsv.x() += 6.0f;
            }
        }
        else if (rgb.y() == hsv.z())
        {
            hsv.x() = 2.0f + (rgb.z() - rgb.x()) / gap;
        }
        else
        {
            hsv.x() = 4.0f + (rgb.x() - rgb.y()) / gap;
        }
        hsv.y() = gap / hsv.z();
    }
    else
    {
        hsv.x() = 0.0f;
        hsv.y() = 0.0f;
    }
    return hsv;
}
Eigen::Vector3f hsv2rgb(const Eigen::Vector3f & hsv)
{
    Eigen::Vector3f hsv2 = hsv, rgb;
    if (hsv2.y() > 0.0f)
    {

        if (hsv2.x() < 0.0f)
            hsv2.x() += 6.0f;

        if (hsv2.x() >= 6.0f)
            hsv2.x() -= 6.0f;

        int32_t  i = (int32_t)hsv2.x();
        float f = hsv2.x() - (float)i;

        float p = hsv2.z() * (1.0f - hsv.y());

#define q	(hsv2.z() * (1.0f - hsv2.y() * f))
#define t	(hsv2.z() * (1.0f - hsv2.y() * (1.0f - f)))

        switch (i)
        {
        case 0: rgb.x() = hsv2.z(); rgb.y() = t; rgb.z() = p; break;
        case 1: rgb.x() = q; rgb.y() = hsv2.z(); rgb.z() = p; break;
        case 2: rgb.x() = p; rgb.y() = hsv2.z(); rgb.z() = t; break;
        case 3: rgb.x() = p; rgb.y() = q; rgb.z() = hsv2.z(); break;
        case 4: rgb.x() = t; rgb.y() = p; rgb.z() = hsv2.z(); break;
        case 5: rgb.x() = hsv2.z(); rgb.y() = p; rgb.z() = q; break;
        }

#undef q
#undef t
    }
    else
    {
        rgb.x() = hsv.z();
        rgb.y() = hsv.z();
        rgb.z() = hsv.z();
    }
    return rgb;
}

Eigen::Matrix3f T_Matrix_PCS(const Eigen::Matrix3f & T_color_mat)
{
    Eigen::Vector3f W1 = T_color_mat * Eigen::Vector3f(1.0f, 1.0f, 1.0f);
    Eigen::Vector3f W2 = xy2XYZ(D50_white_xy);

    Eigen::Vector3f scale(
        W2(0) / W1(0),
        W2(1) / W1(1),
        W2(2) / W1(2));

    Eigen::Matrix3f T_PCS_Matrix = scale.asDiagonal() * T_color_mat;
    return T_PCS_Matrix.inverse();
}


Eigen::Matrix3f BradfordCromaticAdaptationMatrix(
    const Eigen::Vector3f & C_source_WXYZ,
    const Eigen::Vector3f & C_destination_WXYZ)
{
    Eigen::Vector3f PS = Bradford_MA * C_source_WXYZ;
    PS << 1.0f / PS.x(), 1.0f / PS.y(), 1.0f / PS.z();
    Eigen::Vector3f PD = Bradford_MA * C_destination_WXYZ;

    PS.x() = std::max(PS.x(), 0.0f);
    PS.y() = std::max(PS.y(), 0.0f);
    PS.z() = std::max(PS.z(), 0.0f);
    PD.x() = std::max(PD.x(), 0.0f);
    PD.y() = std::max(PD.y(), 0.0f);
    PD.z() = std::max(PD.z(), 0.0f);
    //maybe some error checking should go here
    Eigen::Matrix3f T_CA = Bradford_MA_inv * PD.asDiagonal() * (PS).asDiagonal() * Bradford_MA;
    return T_CA;
}

Eigen::Vector2f CCT2xy(float ct)
{
    Eigen::Vector2f xy;

    double x = 0;

    double ctd = ct;

    if (ctd >= 1600.0 && ctd < 4000.0)
    {
        x =
            -0.2661239 * 1000000000 / (ctd * ctd * ctd)
            - 0.234358f * 1000000 / (ctd * ctd)
            + 0.8776956f * 1000 / ctd
            + 0.17991f;
    }
    else if (ctd >= 4000.0 && ctd < 20000.0)
    {
        x =
            -3.0258469 * 1000000000 / (ctd * ctd * ctd)
            + 2.1070379 * 1000000 / (ctd * ctd)
            + 0.2226347 * 1000 / ctd
            + 0.24039f;

    }

    double y = 0.0;
    if (ctd >= 1600.0 && ctd < 2222.0)
    {
        y =
            -1.1063814 * x * x * x
            - 1.34811020 * x * x
            + 2.18555832 * x
            - 0.20219683;
    }
    else if (ctd >= 2222.0 && ctd < 4000.0)
    {
        y =
            -0.9549476 * x * x * x
            - 1.37418593 * x * x
            + 2.09137015 * x
            - 0.16748867;
    }
    else if (ctd >= 4000.0 && ctd < 20000.0)
    {
        y =
            3.081758 * x * x * x
            - 5.8733867 * x * x
            + 3.75112997 * x
            - 0.37001483;
    }

    xy.x() = float(x);
    xy.y() = float(y);

    return xy;
}

float xy2CCT(const Eigen::Vector2f & xy)
{
    double xe = 0.3366;
    double ye = 0.1735;
    double n = (xy.x() - xe) / (xy.y() - ye);
    double A0 = -949.86315,
        A1 = 6253.80338,
        t1 = 0.92159,
        A2 = 28.70599,
        t2 = 0.20039,
        A3 = 0.00004,
        t3 = 0.07125;
    float ct = float(
        A0 + A1 * std::exp(-n / t1) + A2 * std::exp(-n / t2) + A3 * exp(-n / t3)
        );
    return ct;
}


float findLinearInterpolationCoefficient(
    const float calibColortemp1,
    const float calibColortemp2,
    const float userColortemp)
{
    // DNG SDK (dng_color_spec): unknown (<= 0) or equal calibration temperatures
    // mean a single-illuminant profile -> use set 1 entirely
    if (calibColortemp1 <= 0.0f || calibColortemp2 <= 0.0f || calibColortemp1 == calibColortemp2)
    {
        return 1.0f;
    }
    if (userColortemp <= calibColortemp1)
    {
        return 1.0f;
    }
    else if (userColortemp > calibColortemp1 && userColortemp < calibColortemp2)
    {
        return  ((1.0f / userColortemp) - (1.0f / calibColortemp2)) /
            ((1.0f / calibColortemp1) - (1.0f / calibColortemp2));
    }
    else
    {
        return 0.0f;
    }
}

Eigen::Vector2f cameraNeutralToXy(
    const Eigen::Vector3f & camera_neutral,
    const Eigen::Matrix3f & T_CM1,
    const Eigen::Matrix3f & T_CM2,
    const float calibColortemp1,
    const float calibColortemp2)
{
    Eigen::Vector2f start_it(0.33242f, 0.34743f); // xy color white for dng 5500
    float alpha = 0.0f;
    Eigen::Vector2f prev_val(0.0f, 0.0f);
    Eigen::Matrix3f T_Cam_XYZ;
    int max_iter = 100;
    int i = 0;
    ColorTemperature temp(start_it);
    while ((start_it - prev_val).norm() > 0.00001f && i < max_iter)
    {
        prev_val = start_it;
        //float color_temp = xy2CCT(start_it);
        float color_temp = temp.temperature();
        float alpha = findLinearInterpolationCoefficient(calibColortemp1, calibColortemp2, color_temp);
        //debug info
        printf(" interpolation coeffs:  %f \n", alpha);

        T_Cam_XYZ = alpha * T_CM1 + (1 - alpha) * T_CM2;
        start_it = XYZ2xy(T_Cam_XYZ.inverse() * camera_neutral);
        temp.setXyWhite(start_it);
        ++i;

        if (i == max_iter)
        {
            printf("CameraNeutralToCiexyWB cannot converge, max iteration (%d) reached \n", max_iter);
            start_it = (prev_val + start_it) / 2.0f;
        }

    }

    return start_it;
}
}
