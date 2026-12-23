#include "color/color_temperature.h"

#include <cmath>

namespace color
{

// Table from Wyszecki & Stiles, "Color Science", second edition, page 228.
// The book prints 0.24702 at 325, which breaks the row. The value of the black body is 0.24792.

struct ruvt
{
    float r;
    float u;
    float v;
    float t;
};
static const float tint_scale = -3000.0f;
static const ruvt temp_table[] =
{
    { 0.0f, 0.18006f, 0.26352f, -0.24341f },
    { 10.0f, 0.18066f, 0.26589f, -0.25479f },
    { 20.0f, 0.18133f, 0.26846f, -0.26876f },
    { 30.0f, 0.18208f, 0.27119f, -0.28539f },
    { 40.0f, 0.18293f, 0.27407f, -0.30470f },
    { 50.0f, 0.18388f, 0.27709f, -0.32675f },
    { 60.0f, 0.18494f, 0.28021f, -0.35156f },
    { 70.0f, 0.18611f, 0.28342f, -0.37915f },
    { 80.0f, 0.18740f, 0.28668f, -0.40955f },
    { 90.0f, 0.18880f, 0.28997f, -0.44278f },
    { 100.0f, 0.190320f, 0.293260f, -0.47888f },
    { 125.0f, 0.194620f, 0.301410f, -0.58204f },
    { 150.0f, 0.199620f, 0.309210f, -0.70471f },
    { 175.0f, 0.205250f, 0.316470f, -0.84901f },
    { 200.0f, 0.211420f, 0.323120f, -1.0182f },
    { 225.0f, 0.218070f, 0.329090f, -1.2168f },
    { 250.0f, 0.225110f, 0.334390f, -1.4512f },
    { 275.0f, 0.232470f, 0.339040f, -1.7298f },
    { 300.0f, 0.240100f, 0.343080f, -2.0637f },
    { 325.0f, 0.247920f, 0.346550f, -2.4681f },
    { 350.0f, 0.255910f, 0.349510f, -2.9641f },
    { 375.0f, 0.264000f, 0.352000f, -3.5814f },
    { 400.0f, 0.272180f, 0.354070f, -4.3633f },
    { 425.0f, 0.280390f, 0.355770f, -5.3762f },
    { 450.0f, 0.288630f, 0.357140f, -6.7262f },
    { 475.0f, 0.296850f, 0.358230f, -8.5955f },
    { 500.0f, 0.305050f, 0.359070f, -11.324f },
    { 525.0f, 0.313200f, 0.359680f, -15.628f },
    { 550.0f, 0.321290f, 0.360110f, -23.325f },
    { 575.0f, 0.329310f, 0.360380f, -40.770f },
    { 600.0f, 0.337240f, 0.360510f, -116.45f }
};

ColorTemperature::ColorTemperature()
{
}

ColorTemperature::ColorTemperature(float temperature, float tint) :
    m_temperature(temperature), m_tint(tint)
{
}

ColorTemperature::ColorTemperature(const Eigen::Vector2f & chromaticity_white_coord)
{
    setXyWhite(chromaticity_white_coord);
}


//code from adobe dng, dng_temperature.cpp, line 74
void ColorTemperature::setXyWhite(const Eigen::Vector2f & chromaticity_white_coord)
{
    // Convert to uv space.
    float x = chromaticity_white_coord.x();
    float y = chromaticity_white_coord.y();

    float u = 2.0f * x / (1.5f - x + 6.0f * y);
    float v = 3.0f * y / (1.5f - x + 6.0f * y);

    // Search for line pair coordinate is between.
    float last_dt = 0.0f;
    float last_dv = 0.0f;
    float last_du = 0.0f;

    for (int index = 1; index <= 30; ++index)
    {
        // Convert slope to delta-u and delta-v, with length 1.
        float du = 1.0;
        float dv = temp_table[index].t;
        float len = std::sqrt(1.0f + dv * dv);
        du /= len;
        dv /= len;
        // Find delta from black body point to test coordinate.
        float uu = u - temp_table[index].u;
        float vv = v - temp_table[index].v;

        // Find distance above or below line.
        float dt = -uu * dv + vv * du;
        // If below line, we have found line pair.
        if (dt <= 0.0f || index == 30)
        {
            // Find fractional weight of two lines.
            if (dt > 0.0f)
                dt = 0.0f;
            dt = -dt;
            float f;

            if (index == 1)
            {
                f = 0.0f;
            }
            else
            {
                f = dt / (last_dt + dt);
            }
            // Interpolate the temperature.
            m_temperature = 1.0E6f / (temp_table[index - 1].r * f +
                                      temp_table[index].r * (1.0f - f));
            // Find delta from black body point to test coordinate.
            uu = u - (temp_table[index - 1].u * f +
                      temp_table[index].u * (1.0f - f));
            vv = v - (temp_table[index - 1].v * f +
                      temp_table[index].v * (1.0f - f));
            // Interpolate vectors along slope.
            du = du * (1.0f - f) + last_du * f;
            dv = dv * (1.0f - f) + last_dv * f;

            len = sqrt(du * du + dv * dv);
            du /= len;
            dv /= len;
            // Find distance along slope.
            m_tint = (uu * du + vv * dv) * tint_scale;

            break;
        }
        // Try next line pair.
        last_dt = dt;
        last_du = du;
        last_dv = dv;
    }
}

//code from adobe dng sdk, dng_temperature, line 178
Eigen::Vector2f ColorTemperature::xyWite() const
{
    // Find inverse temperature to use as index.
    float r = 1.0E6f / m_temperature;
    // Convert tint to offset is uv space.
    float offset = m_tint * (1.0f / tint_scale);

    // Search for line pair containing coordinate.
    for (int index = 0; index <= 29; ++index)
    {
        if (r < temp_table[index + 1].r || index == 29)
        {
            // Find relative weight of first line.
            float f = (temp_table[index + 1].r - r) /
                (temp_table[index + 1].r - temp_table[index].r);

            // Interpolate the black body coordinates.
            float u = temp_table[index].u * f +
                temp_table[index + 1].u * (1.0f - f);
            float v = temp_table[index].v * f +
                temp_table[index + 1].v * (1.0f - f);

            // Find vectors along slope for each line.
            float uu1 = 1.0f;
            float vv1 = temp_table[index].t;
            float uu2 = 1.0f;
            float vv2 = temp_table[index + 1].t;

            float len1 = sqrt(1.0f + vv1 * vv1);
            float len2 = sqrt(1.0f + vv2 * vv2);

            uu1 /= len1;
            vv1 /= len1;

            uu2 /= len2;
            vv2 /= len2;

            // Find vector from black body point.
            float uu3 = uu1 * f + uu2 * (1.0f - f);
            float vv3 = vv1 * f + vv2 * (1.0f - f);

            float len3 = std::sqrt(uu3 * uu3 + vv3 * vv3);

            uu3 /= len3;
            vv3 /= len3;
            // Adjust coordinate along this vector.
            u += uu3 * offset;
            v += vv3 * offset;

            // Convert to xy coordinates.
            return Eigen::Vector2f(
                1.5f * u / (u - 4.0f * v + 2.0f),
                v / (u - 4.0f * v + 2.0f));

            break;
        }
    }
    return Eigen::Vector2f(0.0f, 0.0f);
}

const float & ColorTemperature::tint() const
{
    return m_tint;
}

float & ColorTemperature::tint()
{
    return m_tint;
}

const float & ColorTemperature::temperature() const
{
    return m_temperature;
}

float & ColorTemperature::temperature()
{
    return m_temperature;
}

void ColorTemperature::setTemperature(float temperature)
{
    m_temperature = temperature;
}

void ColorTemperature::setTint(float tint)
{
    m_tint = tint;
}

void ColorTemperature::setTempTint(float temperature, float tint)
{
    m_temperature = temperature;
    m_tint = tint;
}



}
