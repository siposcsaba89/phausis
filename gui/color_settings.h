#pragma once
#include <imgui/imgui.h>
#include <Eigen/Dense>
#include <vector>
#include <set>
#include "CVLight/raw.h"
#include <CVLight/cv_light.h>
#include <gui/events.h>

namespace pl
{
namespace gui
{

class ColorSettings
{
public:
    ColorSettings();
    bool update(cvl::ColorParameters & data,
        const cvl::TableF & tone_curve,
                std::vector<Event> & events,
                uint32_t * hist);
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