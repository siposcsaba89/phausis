#pragma once

#include <Eigen/Dense>

namespace color
{
    class ColorTemperature
    {
    public:
        ColorTemperature();
        ColorTemperature(float temperature, float tint);
        ColorTemperature(const Eigen::Vector2f & chromaticity_white_coord);
        void setXyWhite(const Eigen::Vector2f & chromaticity_white_coord);
        Eigen::Vector2f xyWite() const;
        const float & tint() const;
        float & tint();
        const float & temperature() const;
        float & temperature();
        void setTemperature(float temperature);
        void setTint(float tint);
        void setTempTint(float temperature, float tint);
    private:
        float m_tint = 0.0f;
        float m_temperature = 0.0f;
    };
}
