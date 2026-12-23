#include "color_settings.h"
#include "gui_utils.h"

namespace pl
{
namespace gui
{

ColorSettings::ColorSettings()
{
}

bool ColorSettings::update(color::ColorParameters & data, 
                           const color::TableF & tone_curve,
                           std::vector<Event> & events,
                            uint32_t * hist)
{
    events.clear();
    if (data.tone_control_points.size() > 0)
        m_control_points = data.tone_control_points;

    m_had_action = false;
    ImGui::Begin("Tone");
    ImVec2 minr = ImGui::GetWindowContentRegionMin();

    //Tone Curve
    {
        ImVec2 maxr = ImGui::GetWindowContentRegionMax();
        {
            ImGui::BeginChild("Curv", ImVec2(maxr.x - minr.x, maxr.x - minr.x), true,
                ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize
            );
            auto i_win_pos = ImGui::GetWindowPos();
            auto i_win_size = ImGui::GetWindowSize();

            Eigen::Vector2f win_pos = imvec2eigen(i_win_pos);

            Eigen::Vector2f win_size = imvec2eigen(i_win_size);


            //static bool moving_point_active = false;

            if (ImGui::IsMouseHoveringRect(i_win_pos, i_win_pos + i_win_size) && ImGui::IsMouseClicked(0))
            {
                auto mp = ImGui::GetMousePos();
                auto pos = imvec2eigen(ImVec2((mp.x - win_pos.x()) / win_size.x(), 1.0f - ((mp.y - win_pos.y()) / win_size.y())));

                for (size_t i = 0; i < m_control_points.size(); ++i)
                {
                    if ((m_control_points[i] - pos).norm() < 0.05)
                    {
                        m_current_selected = int(i);
                        break;
                    }
                }
                if (m_current_selected < 0)
                {
                    m_control_points.push_back(pos);
                    m_current_selected = int(m_control_points.size() - 1);
                    m_had_action = true;
                }
            }
            if (ImGui::IsMouseHoveringRect(i_win_pos, i_win_pos + i_win_size) && ImGui::IsMouseDown(0) &&
                m_current_selected > 0)
            {

                Eigen::Vector2f delta = imvec2eigen(ImGui::GetIO().MouseDelta).cwiseProduct(win_size.cwiseInverse());
                delta.y() *= -1;
                m_control_points[m_current_selected] += delta;
                m_had_action = true;
            }
            if (!ImGui::IsMouseDown(0))
            {
                auto mp = ImGui::GetMousePos();
                if (m_current_selected > 0 &&
                    (mp.x > win_pos.x() + win_size.x() ||
                        mp.y > win_pos.y() + win_size.y() ||
                        mp.x < win_pos.x() || mp.y < win_pos.y()))
                {
                    std::vector<Eigen::Vector2f> tmp(m_control_points.size() - 1);
                    for (int j = 0, i = 0; j < int(m_control_points.size()); ++j)
                    {
                        if (j != m_current_selected)
                        {
                            tmp[i] = m_control_points[j];
                            ++i;
                        }
                    }
                    std::swap(tmp, m_control_points);
                    m_had_action = true;
                }
                m_current_selected = -1;
            }
            if (ImGui::IsMouseHoveringRect(i_win_pos, i_win_pos + i_win_size) && ImGui::IsMouseClicked(1))
            {
                auto mp = ImGui::GetMousePos();
                auto pos = imvec2eigen(ImVec2((mp.x - win_pos.x()) / win_size.x(), 1.0f - ((mp.y - win_pos.y()) / win_size.y())));

                for (auto it = m_control_points.begin(); it != m_control_points.end(); ++it)
                {
                    if ((*it - pos).norm() < 0.05)
                    {
                        m_had_action = true;
                        m_control_points.erase(it);
                        break;
                    }
                }
            }


            auto dl = ImGui::GetWindowDrawList();
            for (auto & p : m_control_points)
            {
                //std::cout << "pos : " << p.x() << "  " << p.y() << std::endl;
                dl->AddCircleFilled(eigen2imvec(
                    (Eigen::Vector2f(p.x(), 1 - p.y())).cwiseProduct(win_size) + win_pos
                ), 5, ImColor(255, 255, 255));
            }
            if (m_had_action)
                data.tone_control_points = m_control_points;
            {

                m_im_line.resize(tone_curve.width);
                for (size_t i = 0; i < 1025; ++i)
                {
                    float v = i / 1025.0f;
                    m_im_line[i] = eigen2imvec((Eigen::Vector2f(v, 1 - tone_curve.table_data[i])).cwiseProduct(win_size) + win_pos);
                }
                dl->AddPolyline(m_im_line.data(), int(m_im_line.size()), IM_COL32(255, 255, 255, 255), 1.0f, ImDrawFlags_None);

                float hist_max = 0;

                for (int i = 0; i < 3 * 256; ++i)
                {
                    if (hist[i] > hist_max)
                        hist_max = float(hist[i]);
                }


                std::vector<ImVec2> hist_red(256), hist_blue(256), hist_green(256);
                
                for (int i = 0; i < 256; ++i)
                {
                    float v =  (i + 5) / 265.0f;
                    hist_red[i] = eigen2imvec((Eigen::Vector2f(v, 1 - hist[i] / hist_max)).cwiseProduct(win_size) + win_pos);
                    hist_green[i] = eigen2imvec((Eigen::Vector2f(v, 1 - hist[i + 256] / hist_max)).cwiseProduct(win_size) + win_pos);
                    hist_blue[i] = eigen2imvec((Eigen::Vector2f(v, 1 - hist[i + 2 * 256] / hist_max)).cwiseProduct(win_size) + win_pos);
                }
                dl->AddPolyline(hist_red.data(), int(hist_red.size()), IM_COL32(255, 0, 0, 255), 1.0f, ImDrawFlags_None);
                dl->AddPolyline(hist_green.data(), int(hist_green.size()), IM_COL32(0, 255, 0, 255), 1.0f, ImDrawFlags_None);
                dl->AddPolyline(hist_blue.data(), int(hist_blue.size()), IM_COL32(0, 0, 255, 255), 1.0f, ImDrawFlags_None);
                
            }
            ImGui::EndChild();
        }
    }
    /// color stuff
    {
        ImGui::BeginChild("Color", ImVec2(0, 0), true,
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize);
        ImGui::PushItemWidth(-1);
        bool ctc = ImGui::SliderFloat("##ctemp", &data.color_temprature.temperature(), 1000.0f, 10500.0f,
            "Temperature %.3f");
        ImGui::PopItemWidth();
        ImGui::PushItemWidth(-1);
        bool cttc = ImGui::SliderFloat("##cting", &data.color_temprature.tint(), -100.0f, 100.0f,
            "Tint %.3f");
        ImGui::PopItemWidth();
        ImGui::PushItemWidth(-1);
        bool ec = ImGui::SliderFloat("##cexposure", &data.exposure, -10.0f, 10.0f,
            "Exposure %.3f");
        ImGui::PopItemWidth();
        ImGui::PushItemWidth(-1);
        bool sc = ImGui::SliderFloat("##cshadows", &data.shadows, -100.0f, 100.0f,
            "Shadows %.3f");
        ImGui::PopItemWidth();
        m_had_action = m_had_action || ctc || cttc || ec || sc;

        ImGui::EndChild();
    }
    ImGui::End();

    static bool m_had_action_prev = false;

    if (m_had_action_prev && ImGui::IsMouseReleased(0)) // left mouse released and had action previously
    {
        events.push_back(Event(EVENT_ID_COLOR_PARAMETERS_CHANGED));
        m_had_action_prev = false;
    }
    
    if (m_had_action)
        m_had_action_prev = true;
    return m_had_action;
}

ColorSettings::~ColorSettings()
{
}


}
}
