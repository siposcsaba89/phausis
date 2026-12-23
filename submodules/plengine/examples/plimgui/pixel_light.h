#pragma once
#include "window.h"
#include <memory>
#include <napalm/napalm.h>
#include <raw_light/raw_light.h>
#include <memory>
#include "gui/color_settings.h"
#include "gui/file_browser.h"
#include "gui/preview_window.h"
#include <app_utils/app_utils.h>
#include <app_utils/command_queue.hpp>
#include "plengine/operands.h"
#include <plengine/debayer.h>
#include <plengine/hsv_correction.h>
#include <plengine/tone_mapping.h>
#include <plengine/cmd_histogram.h>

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
    void process(const color::UserCameraProfile & usr_cam_prof, const color::CameraProfile & cam_prof);
    void selectProfile(size_t index);
    void updatePreviewMatrices();
    bool updateProfileSelector();
    bool createUpdateCommandPipe(std::shared_ptr<rl::RawFileLoader> & loader);

private:

    struct RawCameraData
    {
        color::CameraProfile cam_prof;
        std::vector<color::CameraProfile> available_profiles;
        size_t selected_profile = 0;
        cmd::ImgOperand raw_img;
        std::unique_ptr<napalm::Img> d_raw_img_linearized;
        cmd::ImgOperand rgba_img_demosaiced;
    } m_d_raw_camera_data;

    struct PrewiewData
    {
        bool need_processing = true;
        napalm::Img * latest = nullptr;
        cmd::ImgOperand rgba_img[2];
    } m_preview_data;

    //
    struct ProcessingData
    {
        void allocate(napalm::Context & ctx, const napalm::ImgRegion & img_size,
            const napalm::ImgFormat & format)
        {
            //todo  - only if the memory is greather than the current allocated size
            if (!rgba_img[0].d_img || rgba_img[0].d_img->img_size < img_size || rgba_img[0].d_img->format != format)
            {
                rgba_img[0].d_img.reset(ctx.createImg(format, img_size,
                    napalm::MEM_FLAG_READ_WRITE |
                    napalm::MEM_FLAG_ALLOC_HOST_PTR));
                rgba_img[1].d_img.reset(ctx.createImg(format, img_size,
                    napalm::MEM_FLAG_READ_WRITE |
                    napalm::MEM_FLAG_ALLOC_HOST_PTR));
            }
        }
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
    std::unique_ptr<cmd::Histogram> m_histogram;

    //camera profile user settings
    color::UserCameraProfile m_user_cam_prof;


    //undo redo functionality
    std::vector<std::pair<Event, color::ColorParameters>> m_event_queue;
    size_t m_event_idx = 0;
};
}
