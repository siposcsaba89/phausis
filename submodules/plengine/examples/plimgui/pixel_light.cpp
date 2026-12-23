#include "pixel_light.h"
#include <thread>
#include <imgui.h>
#include <GLFW/glfw3.h>
#include <vector>
#include <opencv2/opencv.hpp>
#include <gui/save_file_dialog.h>
#include <CVLight/camera_look.h>
#include <color/conversion.h>
#include <CVLight/img_io.h>
#include <stdexcept>
#include <iostream>

namespace pl
{
PixelLight::PixelLight(int argc, const char * argv[])
{
    m_app_cfg_data = m_app_cfg.getCfg();

    m_window.reset(new Window(1600, 900));
    napalm::GLSharedInfo window_data;
    m_window->getWindowData(window_data);
    auto * platforms_and_devices = napalm::getPlatformAndDeviceInfo("OpenCL");
    if (platforms_and_devices)
    {
        napalm::PlatformAndDeviceInfo &other = *platforms_and_devices;
        for (int32_t i = 0; i < other.num_platforms; ++i)
        {
            std::cout << other.platforms[i] << std::endl;
            for (int32_t j = 0; j < other.num_devices[i]; ++j)
            {
                std::cout << "\t" << other.device_names[i][j] << std::endl;
            }
        }
        delete platforms_and_devices;
    }

    m_ctx = napalm::createContext("OpenCL", 2, 0, 5, &window_data);
    if (!m_ctx)
    {
        // the destructor does not run when the constructor throws; m_window is
        // a unique_ptr member and is released by normal member destruction
        throw std::runtime_error("Cannot create OpenCL context!");
    }

    // command pipe initialization
    {
        m_debayer.reset(new cmd::Debayer(*m_ctx));
        m_hsv_correction.reset(new cmd::HSVCorrection(*m_ctx));
        m_tone_mapping.reset(new cmd::ToneMapping(*m_ctx));
        m_histogram.reset(new cmd::Histogram(*m_ctx));
        m_command_pipe.reset(new au::CommandPipe());
        m_command_pipe->m_command_pipe.push_back(m_debayer.get());
        m_command_pipe->m_command_pipe.push_back(m_hsv_correction.get());
        m_command_pipe->m_command_pipe.push_back(m_tone_mapping.get());
        m_command_pipe->m_command_pipe.push_back(m_histogram.get());
    }

    //set latest dir
    m_ui.file_browser.setCurrentDirectory(
        m_app_cfg_data.user_directories.open_directory
    );
}

PixelLight::~PixelLight()
{
    // get latest dir and save to config file
    m_app_cfg_data.user_directories.open_directory =
        m_ui.file_browser.getCurrentDirectory();
    m_app_cfg.setCfg(m_app_cfg_data);
    //end config stuff

    // make sure all queued GPU work is done before releasing anything
    if (m_ctx)
        m_ctx->finish(0);

    // 1. release GL-shared / CL images and GL textures while both the CL context
    //    and the GL context are still alive
    m_command_pipe.reset();
    m_debayer.reset();
    m_hsv_correction.reset();
    m_tone_mapping.reset();
    m_histogram.reset();
    m_preview_data.latest = nullptr;
    for (int i = 0; i < 2; ++i)
    {
        m_preview_data.rgba_img[i].d_img.reset();
        m_processing_data.rgba_img[i].d_img.reset();
    }
    m_d_raw_camera_data.raw_img.d_img.reset();
    m_d_raw_camera_data.d_raw_img_linearized.reset();
    m_d_raw_camera_data.rgba_img_demosaiced.d_img.reset();
    m_ui.file_browser.releaseGL(); // glDeleteTextures needs the GL context

    // 2. destroy the compute context
    if (m_ctx)
    {
        napalm::destroyContext(m_ctx);
        m_ctx = nullptr;
    }

    // 3. destroy window (also shuts down ImGui backends and calls glfwTerminate)
    m_window.reset();
}

void PixelLight::run()
{
#if 0
    glBindTexture(GL_TEXTURE_2D, d_raw_img_linearized->getGLTextureID());
    GLint swizzleMask[] = { GL_RED, GL_RED, GL_RED, GL_ALPHA };
    glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, swizzleMask);
    glBindTexture(GL_TEXTURE_2D, 0);
#endif
    bool se = false;
    std::shared_ptr<rl::RawFileLoader> selected_file;

    std::map<EventId, bool> enabled_events; // possible events on global menu / settings
    enabled_events[EVENT_ID_OPEN_IMG] = true;
    std::vector<Event> events; // events from the global menu and settings

    pl::SaveFileDialog save_file_dialog;
    save_file_dialog.setCurrentDirectory(
        m_app_cfg_data.user_directories.save_directory
    );
    pl::SaveFileDialog save_file_dialog_preview;
    save_file_dialog_preview.setCurrentDirectory(
        m_app_cfg_data.user_directories.save_directory
    );

    std::unique_ptr<cvl::ImgWriter> img_writer_jpg = 
        cvl::ImgWriter::create(*m_ctx);
    bool open_mode = false;
    while (m_window->beginRender(enabled_events, events) && !se)
    {

        ImGui::Begin("stat");
        ImGui::Text("Application average %.3f ms/frame (%.1f FPS)",
                    1000.0f / ImGui::GetIO().Framerate, ImGui::GetIO().Framerate);
        ImGui::End();

        {
            if (!selected_file || open_mode)
            {
                auto selected_file_tmp = m_ui.file_browser.update();
                if (selected_file_tmp)
                {
                    // create memory for current img pipeline
                    if (createUpdateCommandPipe(selected_file_tmp))
                    {
                        selected_file = selected_file_tmp;
                        m_preview_data.need_processing = true;
                        // update app config data
                        m_app_cfg_data.user_directories.opened_files.push_back(
                            m_ui.file_browser.getSelectedFilePath());
                        open_mode = false;
                    }
                    else
                    {
                        std::cerr << "Cannot open file: "
                                  << m_ui.file_browser.getSelectedFilePath() << std::endl;
                    }
                }

            }
            else
            {
                if (m_preview_data.need_processing)
                {
                    m_user_cam_prof.updateCameraProfile(m_d_raw_camera_data.cam_prof);
                    process(m_user_cam_prof, m_d_raw_camera_data.cam_prof);
                    m_ctx->finish(0);
                }

                m_preview_data.need_processing = false;

                {
                    auto tex_id = m_preview_data.latest->getGLTextureID();
                    //auto tex_id = m_preview_data.d_rgba_img_demosaiced->getGLTextureID();

                    m_ui.preview_window.updateUI(tex_id);
                }
                if (!events.empty())
                {
                    for (auto & e : events)
                    {
                        switch (e.event_id)
                        {
                        case EVENT_ID_UNDO:
                            if (m_event_idx > 0)
                            {
                                --m_event_idx;
                                m_user_cam_prof.color_params = m_event_queue[m_event_idx].second;
                                m_preview_data.need_processing = true;
                            }
                            break;
                        case EVENT_ID_REDO:
                            if (m_event_queue.size() > 0 && m_event_idx < m_event_queue.size() - 1)
                            {
                                ++m_event_idx;
                                m_user_cam_prof.color_params = m_event_queue[m_event_idx].second;
                                m_preview_data.need_processing = true;
                            }
                            break;
                        case EVENT_ID_SAVE_PREVIEW_IMG:
                        {
                            save_file_dialog_preview.show("Save preview image", "*.(jpg|jpeg|JPG)");
                            break;
                        }
                        case EVENT_ID_SAVE_IMG:
                        {
                            save_file_dialog.show("Save image", "*.(jpg|jpeg|JPG)");
                            break;
                        }
                        case EVENT_ID_OPEN_IMG:
                        {
                            open_mode = true;
                            break;
                        }
                        default:
                            break;
                        }
                    }
                }
                //else
                {
                    std::vector<Event> event_list;
                    {
                        bool color_params_changed = false;
                        auto & tone_params = m_tone_mapping->getParams();
                        auto d_his = m_histogram->getHistogram();
                        uint32_t * his = (uint32_t*)d_his->map();

                        color_params_changed = m_ui.color_settings.update(m_user_cam_prof.color_params,
                                tone_params.tone_table,
                                event_list,
                                his);
                        color_params_changed |= updateProfileSelector();

                        d_his->unmap();
                        if (color_params_changed)
                        {
                            m_preview_data.need_processing = true;
                        }
                        for (auto & e : event_list)
                        {
                            if (m_event_queue.size() > 0)
                                m_event_queue.resize(m_event_idx + 1);
                            m_event_queue.push_back({ e, m_user_cam_prof.color_params });
                            m_event_idx = m_event_queue.size() - 1;
                        }
                    }
                }
            }
        }
        m_ctx->finish(0);
        if (save_file_dialog_preview.update())
        {
            img_writer_jpg->write(save_file_dialog_preview.getFileNameSaveTo(), *m_preview_data.latest);
        }
        if (save_file_dialog.update())
        {
            ///allocate memory
            auto & img = m_d_raw_camera_data.rgba_img_demosaiced.d_img;
            //todo : do it with the size given by the user
            napalm::ImgRegion img_size = img->img_size;
            napalm::ImgFormat img_format = img->format;

            m_processing_data.allocate(*m_ctx, img_size, img_format);

            Eigen::Matrix3f T_Orig_ImgDest = Eigen::Matrix3f::Identity();

            //update image space transformation matrices
            T_Orig_ImgDest(0) = img->img_size.x / (float)img_size.x;
            T_Orig_ImgDest(4) = img->img_size.y / (float)img_size.y;
            T_Orig_ImgDest = T_Orig_ImgDest.transpose().eval(); // column wise
            m_hsv_correction->getParams().initRawMatrices(*m_ctx, T_Orig_ImgDest,
                m_d_raw_camera_data.cam_prof);

            // update input output
            {
                m_hsv_correction->setInOut(&m_d_raw_camera_data.rgba_img_demosaiced,
                    &m_processing_data.rgba_img[0]);
                m_tone_mapping->setInOut(&m_processing_data.rgba_img[0],
                    &m_processing_data.rgba_img[1]);
            }
            //execute 
            m_hsv_correction->execute();
            m_tone_mapping->execute();
            img_writer_jpg->write(save_file_dialog.getFileNameSaveTo(), 
                *m_processing_data.rgba_img[1].d_img);
            
            // update input output
            //reset input output data
            {
                updatePreviewMatrices();

                m_hsv_correction->setInOut(&m_d_raw_camera_data.rgba_img_demosaiced,
                    &m_preview_data.rgba_img[0]);
                m_tone_mapping->setInOut(&m_preview_data.rgba_img[0],
                    &m_preview_data.rgba_img[1]);


            }

        }

        m_window->render();
        if (ImGui::IsKeyPressed(ImGuiKey_Escape))
            se = true;
        
        if (m_event_queue.size() > 0 && m_event_idx > 0)
            enabled_events[EVENT_ID_UNDO] = true;
        if (m_event_queue.size() == 0 || m_event_idx == 0)
            enabled_events[EVENT_ID_UNDO] = false;
        if (m_event_queue.size() > 0 && m_event_idx < m_event_queue.size() - 1)
            enabled_events[EVENT_ID_REDO] = true;
        if (m_event_queue.size() == 0 || m_event_idx == m_event_queue.size() - 1)
            enabled_events[EVENT_ID_REDO] = false;

        //events from global ui
        events.clear();
    }

    m_app_cfg_data.user_directories.save_directory =
       save_file_dialog.getCurrentDirectory();

}

void PixelLight::process(const color::UserCameraProfile & usr_cam_prof,
                         const color::CameraProfile & cam_prof)
{
    //hue sat map update
    m_hsv_correction->getParams().update(*m_ctx, cam_prof, usr_cam_prof);
    //tone mapping param set
    m_tone_mapping->getParams().update(*m_ctx, usr_cam_prof);

    // processing command queue
    for (int i = 0; i < 2; ++i)
        m_preview_data.rgba_img[i].d_img->mapGLImage();
    m_ctx->finish(0);

    m_hsv_correction->execute();
    m_ctx->finish(0);
    m_tone_mapping->execute();
    m_ctx->finish(0);
    m_histogram->execute();
    m_ctx->finish(0);

    //unmapping gl shared resources
    for (int i = 0; i < 2; ++i)
        m_preview_data.rgba_img[i].d_img->unmapGLImage();
    m_preview_data.latest = m_preview_data.rgba_img[1].d_img.get();
}

void PixelLight::selectProfile(size_t index)
{
    auto & data = m_d_raw_camera_data;
    data.selected_profile = index;
    data.cam_prof = data.available_profiles[index];
}

void PixelLight::updatePreviewMatrices()
{
    const auto & full = m_d_raw_camera_data.rgba_img_demosaiced.d_img->img_size;
    const auto & preview = m_preview_data.rgba_img[0].d_img->img_size;
    Eigen::Matrix3f T_Sensor_Preview = Eigen::Matrix3f::Identity();
    T_Sensor_Preview(0, 0) = full.x / float(preview.x);
    T_Sensor_Preview(1, 1) = full.y / float(preview.y);
    m_hsv_correction->getParams().initRawMatrices(*m_ctx, T_Sensor_Preview, m_d_raw_camera_data.cam_prof);
}

bool PixelLight::updateProfileSelector()
{
    const auto & data = m_d_raw_camera_data;
    size_t selected = data.selected_profile;
    ImGui::Begin("Profile");
    ImGui::PushItemWidth(-1);
    if (ImGui::BeginCombo("##profile", data.cam_prof.name.c_str()))
    {
        for (size_t i = 0; i < data.available_profiles.size(); ++i)
        {
            ImGui::PushID(int(i));
            if (ImGui::Selectable(data.available_profiles[i].name.c_str(), i == selected))
                selected = i;
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    ImGui::PopItemWidth();
    ImGui::End();
    if (selected == data.selected_profile)
        return false;

    const Eigen::Vector3f camera_white = m_user_cam_prof.camera_white;
    selectProfile(selected);
    updatePreviewMatrices();
    m_user_cam_prof.updateCameraProfile(data.cam_prof, camera_white);
    return true;
}

bool PixelLight::createUpdateCommandPipe(std::shared_ptr<rl::RawFileLoader>& loader)
{
    if (!loader)
        return false;
    //loads raw file into memory, selected by user
    loader->open(m_ctx);
    const auto & raw_img = loader->getRawImage();
    // validate before touching any pipeline state (loader reports failure by
    // leaving the image empty / without camera profiles)
    if (!raw_img.img_data || raw_img.camera_profiles.empty() ||
        raw_img.bounds.w <= 0 || raw_img.bounds.h <= 0)
        return false;

    m_ui.preview_window.updateImage(
        Eigen::Vector2i(raw_img.linearization_info.active_area.w,
                        raw_img.linearization_info.active_area.h)
    );

    auto & profiles = m_d_raw_camera_data.available_profiles;
    profiles = raw_img.camera_profiles;
    color::CameraProfile look;
    if (cvl::findCameraLook(au::executableDirectory() + "/profiles", raw_img.exif_info.camera_name,
                            profiles[0], look))
    {
        profiles.insert(raw_img.approximate_profile ? profiles.begin() : profiles.end(), look);
    }
    selectProfile(0);
    const auto & prof = m_d_raw_camera_data.cam_prof;
    if (raw_img.has_cam_neutral)
    {
        m_user_cam_prof.color_params.color_temprature = color::cameraNeutralToXy(raw_img.camera_neutral,
                                                          prof.T_ColorMatrices[0],
                                                          prof.T_ColorMatrices[1],
                                                          prof.calibration_temperatures[0],
                                                          prof.calibration_temperatures[1]);
    }
    {
        m_user_cam_prof.color_params.gain = raw_img.stage3_gain;
        m_user_cam_prof.color_params.shadow_scale = raw_img.shadow_scale;

        /// memory allocation for the pipeline
        auto &d_raw_img = m_d_raw_camera_data.raw_img.d_img;
        auto new_img_size = napalm::ImgRegion(raw_img.bounds.w, raw_img.bounds.h);
        auto new_img_format = napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R,
            cvl::toNapalm(raw_img.mosaic_info.data_format));
        if (!d_raw_img || d_raw_img->img_size != new_img_size || 
            d_raw_img->format != new_img_format)
        {
            m_d_raw_camera_data.raw_img.d_img.reset(m_ctx->createImg(
                new_img_format,
                new_img_size,
                napalm::MEM_FLAG_READ_WRITE));

        }
        ///upload rdata
        m_d_raw_camera_data.raw_img.d_img->write(raw_img.img_data, napalm::SYNC_MODE_BLOCKING);
    }

    
    /// debayer parameters
    {
        m_debayer->getParams().init(*m_ctx, raw_img.linearization_info, raw_img.mosaic_info);
        m_tone_mapping->getParams().init(*m_ctx);
    } /// end debayer parameters

    /// setting input and output for every module
    {
        m_debayer->setInOut(&m_d_raw_camera_data.raw_img,
                            &m_d_raw_camera_data.rgba_img_demosaiced);
        m_hsv_correction->setInOut(&m_d_raw_camera_data.rgba_img_demosaiced,
                                   &m_preview_data.rgba_img[0]);
        m_tone_mapping->setInOut(&m_preview_data.rgba_img[0],
                                 &m_preview_data.rgba_img[1]);
        m_histogram->setInOut(&m_preview_data.rgba_img[1], nullptr);
    }

    m_d_raw_camera_data.d_raw_img_linearized.reset(m_ctx->createImg(
        napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R,
                          cvl::toNapalm(raw_img.mosaic_info.data_format)),
        napalm::ImgRegion(raw_img.linearization_info.active_area.w,
                          raw_img.linearization_info.active_area.h),
        napalm::MEM_FLAG_READ_WRITE));
    m_debayer->setLinearizedImage(m_d_raw_camera_data.d_raw_img_linearized.get());

    m_d_raw_camera_data.rgba_img_demosaiced.d_img.reset(m_ctx->createImg(
        napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA,
                          cvl::toNapalm(raw_img.mosaic_info.data_format)),
        napalm::ImgRegion(raw_img.linearization_info.active_area.w,
                          raw_img.linearization_info.active_area.h),
        napalm::MEM_FLAG_READ_WRITE));

    /// preview size
    Eigen::Vector2i prev_size = m_ui.preview_window.getPreviewSize();
    for (int i = 0; i < 2; ++i)
    {
        m_preview_data.rgba_img[i].d_img.reset(m_ctx->createImg(
            napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA,
                              napalm::DATA_TYPE_FLOAT),
            napalm::ImgRegion(prev_size.x(),
                              prev_size.y()),
            napalm::MEM_FLAG_READ_WRITE | napalm::MEM_FLAG_CREATE_GL_SHARED));
    }

    updatePreviewMatrices();

    /// finish operations
    m_ctx->finish(0);

    ///not needed to be gl shared image, fix it later
    m_debayer->execute();
    return true;
}
}

int main(int argc, const char * argv[])
{
    pl::PixelLight pl(argc, argv);
    pl.run();
}



