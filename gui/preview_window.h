#pragma once
#include <memory>
#include <CVLight/cv_light.h>
#include <Eigen/Dense>

namespace pl
{
namespace gui
{
class PreviewWindow
{
public:
    PreviewWindow();
    PreviewWindow(const PreviewWindow &) = delete;
    PreviewWindow & operator = (const PreviewWindow &) = delete;
    ~PreviewWindow();
    void updateImage(Eigen::Vector2i img_size);
    Eigen::Vector2i getPreviewSize() const;
    void updateUI(int32_t tex_id);
    const Eigen::Matrix3f T_Preview_Orig() const;
    const Eigen::Matrix3f T_Sensor_Preview() const;
private:
    Eigen::Matrix3f calc_T_Preview_Orig();
private:
    Eigen::Vector2f m_img_size = Eigen::Vector2f(0, 0);
    Eigen::Vector2i m_prev_img_size_rounded = Eigen::Vector2i(0, 0);
    Eigen::Vector2f m_preview_img_size = Eigen::Vector2f(0, 0);
    Eigen::Matrix3f m_T_Preview_Orig = Eigen::Matrix3f::Identity();
};
}
}