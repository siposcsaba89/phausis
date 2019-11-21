#include "preview_window.h"
#include <imgui/imgui.h>

namespace pl
{
namespace gui
{
PreviewWindow::PreviewWindow()
{
}

PreviewWindow::~PreviewWindow()
{
}

void PreviewWindow::updateImage(Eigen::Vector2i img_size)
{
    m_img_size = img_size.cast<float>();
    const float win_rat = m_img_size.y() /
        float(m_img_size.x());
    ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, FLT_MAX), [](ImGuiSizeCallbackData * data) {
        data->DesiredSize = ImVec2(data->DesiredSize.x, data->DesiredSize.x * *(float*)data->UserData);
    }, (void*)&win_rat);
    ImGui::Begin("Demosaiced");// , nullptr, ImVec2(400, 400 * win_rat));
    auto w_s = ImGui::GetContentRegionAvail();
    Eigen::Vector2f curr_prev_size (w_s.x, w_s.y);
    m_prev_img_size_rounded = Eigen::Vector2i(
        (int(w_s.x) / 4) * 4,
        (int(w_s.y) / 4) * 4
    );
    if (curr_prev_size != m_preview_img_size)
    {
        m_preview_img_size = curr_prev_size;
        m_T_Preview_Orig = calc_T_Preview_Orig();
    }
    ImGui::End();
}

Eigen::Vector2i PreviewWindow::getPreviewSize() const
{
    return m_prev_img_size_rounded;
}

void PreviewWindow::updateUI(int32_t tex_id)
{
    {
        const float win_rat = m_img_size.y() /
            float(m_img_size.x());
        ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, FLT_MAX), [](ImGuiSizeCallbackData * data) {
            data->DesiredSize = ImVec2(data->DesiredSize.x, data->DesiredSize.x * *(float*)data->UserData);
        }, (void*)&win_rat);
        ImGui::Begin("Demosaiced");// , nullptr, ImVec2(400, 400 * win_rat));
        auto w_s = ImGui::GetContentRegionAvail();
        ImGui::Image(reinterpret_cast<ImTextureID>(size_t(tex_id)), w_s);
        ImGui::End();

        Eigen::Vector2f curr_prev_size(w_s.x, w_s.y);

        bool recalculate_T_Preview_Orig = 
            (curr_prev_size != m_preview_img_size);
        if (recalculate_T_Preview_Orig)
        {
            m_preview_img_size = curr_prev_size;
            m_T_Preview_Orig = calc_T_Preview_Orig();
        }
    }
}

const Eigen::Matrix3f PreviewWindow::T_Preview_Orig() const
{
    return m_T_Preview_Orig;
}

const Eigen::Matrix3f PreviewWindow::T_Sensor_Preview() const
{
    return m_T_Preview_Orig.inverse();
}

Eigen::Matrix3f PreviewWindow::calc_T_Preview_Orig()
{
    Eigen::Matrix3f ret = Eigen::Matrix3f::Identity();
    ret(0) = m_preview_img_size.x() / m_img_size.x();
    ret(4) = m_preview_img_size.y() / m_img_size.y();
    return ret;
}

}
}


