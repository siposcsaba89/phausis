#pragma once
#include "window.h"
#include <memory>
#include <napalm/napalm.h>
#include <RawLight/raw_light.h>
#include <memory>
#include "gui/color_settings.h"
#include "gui/file_browser.h"
#include "gui/preview_window.h"
#include <CVLight/rgb_linearize.h>
#include <CVLight/hue_sat_map_correction.h>
#include <CVLight/tone_mapping.h>
#include <app_utils/app_utils.h>

namespace pl
{
    class Window;
    class PixelLight
    {
    public:
        PixelLight(int argc, const char * argv[]);
        ~PixelLight();

        void run();
    private:
        void initProcess(
            std::shared_ptr<rl::RawFileLoader> & loader);
        void process(float color_temp, float color_tint, float exposure, float shadows,
            float shadow_scale,
            float gain, const cvl::CameraProfile & cam_prof);
    private:
        struct ProcessingData
        {
            cvl::LinearizationInfo linearization_info;
            cvl::MosaicInfo mosaic_info;
            float exposure = 0.0f;
            float shadows = 5.0f;
            float gain;
            float shadow_scale;
            cvl::CameraProfile cam_prof;


            bool need_processing = true;
            napalm::Img * latest = nullptr;
            cvl::UserCameraProfile user_cam_prof;

            std::unique_ptr<napalm::Img> d_raw_img;
            std::unique_ptr<napalm::Buffer> d_lut;
            std::unique_ptr<napalm::Buffer> d_bayer_pattern_matrix;
            std::unique_ptr<napalm::Buffer> d_RGB_cam;
            std::unique_ptr<napalm::Buffer> d_Final_RGB;
            std::unique_ptr<napalm::Buffer> d_T_Sensor_Preview;

            std::unique_ptr<napalm::Img> d_raw_img_linearized;
            std::unique_ptr<napalm::Img> d_rgba_img_demosaiced;

            std::unique_ptr<napalm::Img> d_rgba_img[3];
        } m_processing_data;
        std::unique_ptr<Window> m_window;
        napalm::Context * m_ctx = nullptr;
        std::unique_ptr<cvl::RGBLinearize> m_linearize;
        std::unique_ptr<cvl::HSVCorrection> m_hsv_correction;
        std::unique_ptr<cvl::ToneMapping> m_tone_mapping;

        /// UI stuff
        struct
        {
            pl::gui::ColorSettings color_settings;
            pl::gui::FileBrowser file_browser;
            pl::gui::PreviewWindow preview_window;
        } m_ui;


        au::ApplicationConfig m_app_cfg;
        au::AppCfgData m_app_cfg_data;
    };
}
