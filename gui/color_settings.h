#pragma once
#include <imgui/imgui.h>
#include <Eigen/Dense>
#include <vector>
#include <set>
#include "CVLight/raw.h"
#include <CVLight/cv_light.h>

namespace pl
{
namespace gui
{

struct ColorParameters
{
    std::vector<Eigen::Vector2f> tone_control_points;
    float color_temperature = 5500.0f;
    float color_tint = 2.7f;
    float exposure = 0.0f;
    float shadows = 5.0f;
    cvl::LUTCurveType lut_curve_type = cvl::LUT_CURVE_TYPE_SPLINE;
};


class ColorSettings
{
public:
    ColorSettings();
    bool update(ColorParameters & data,
        const cvl::TableF & tone_curve);
    ~ColorSettings();
private:
    ColorSettings(const ColorSettings & o) = delete;
    ColorSettings & operator =(const ColorSettings & o) = delete;
private:
    
    std::vector<Eigen::Vector2f>
        m_control_points = { {0.0f, 0.0f} , {1.0f, 1.0f} };
    int m_current_selected = -1;
    bool m_had_action = false;
    std::vector<ImVec2> m_im_line;
     

};

}
}