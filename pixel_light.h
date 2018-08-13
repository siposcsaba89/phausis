#pragma once
#include "window.h"
#include <memory>
#include <napalm/napalm.h>
#include <RawLight/raw_light.h>
#include <memory>
#include "gui/color_settings.h"
#include "gui/file_browser.h"
#include "gui/preview_window.h"
#include <app_utils/app_utils.h>
#include <app_utils/command_queue.hpp>
#include "commands/operands.h"

#include <commands/debayer.h>
#include <commands/hsv_correction.h>
#include <commands/tone_mapping.h>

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
        //void initProcess(
        //    std::shared_ptr<rl::RawFileLoader> & loader);
        void process(float color_temp, float color_tint, float exposure, float shadows,
            float shadow_scale,
            float gain, const cvl::CameraProfile & cam_prof);

        void createUpdateCommandPipe(std::shared_ptr<rl::RawFileLoader> & loader);

    private:
        struct ProcessingData
        {
        //    cvl::LinearizationInfo linearization_info;
        //    cvl::MosaicInfo mosaic_info;
        //    float exposure = 0.0f;
        //    float shadows = 5.0f;
        //    float gain;
        //    float shadow_scale;
            cvl::CameraProfile cam_prof;
        //
        //
            bool need_processing = true;
            napalm::Img * latest = nullptr;
        //    cvl::UserCameraProfile user_cam_prof;
        //
            cmd::ImgOperand raw_img;
        //    std::unique_ptr<napalm::Buffer> d_lut;
        //    std::unique_ptr<napalm::Buffer> d_bayer_pattern_matrix;
        //    std::unique_ptr<napalm::Buffer> d_RGB_cam;
        //    std::unique_ptr<napalm::Buffer> d_Final_RGB;
        //    std::unique_ptr<napalm::Buffer> d_T_Sensor_Preview;
        //
            std::unique_ptr<napalm::Img> d_raw_img_linearized;
            cmd::ImgOperand rgba_img_demosaiced;
        //
            cmd::ImgOperand rgba_img[2];
        } m_processing_data;
        std::unique_ptr<Window> m_window;
        napalm::Context * m_ctx = nullptr;
        /// UI stuff
        struct
        {
            pl::gui::ColorSettings color_settings;
            pl::gui::FileBrowser file_browser;
            pl::gui::PreviewWindow preview_window;
        } m_ui;

        /// Application config type
        au::ApplicationConfig m_app_cfg;
        au::AppCfgData m_app_cfg_data;

        /// Command pipeline
        std::unique_ptr<au::CommandPipe> m_command_pipe;

        /// commands
        std::unique_ptr<cmd::Debayer> m_debayer;
        std::unique_ptr<cmd::HSVCorrection> m_hsv_correction;
        std::unique_ptr<cmd::ToneMapping> m_tone_mapping;

        ///camera profile user settings
        cvl::UserCameraProfile m_user_cam_prof;
    };
}
