#pragma once
#include <imgui/imgui.h>
#include <Eigen/Dense>
#include <vector>
#include <set>
#include "CVLight/raw.h"

namespace cvl
{
namespace gui
{

struct ToneSettingsData
{
    cvl::TableF tone_table;
    std::vector<Eigen::Vector2f> m_control_points;
};

class ToneSettings
{
public:
    ToneSettings();
    bool update(ToneSettingsData & data);
    ~ToneSettings();
private:
    ToneSettings(const ToneSettings & o) = delete;
    ToneSettings & operator =(const ToneSettings & o) = delete;
private:
    
    std::vector<Eigen::Vector2f>
        m_control_points = { {0.0f, 0.0f} , {1.0f, 1.0f} };
    int m_current_selected = -1;
    bool m_had_action = false;
    std::vector<ImVec2> m_im_line;
     

};

}
}