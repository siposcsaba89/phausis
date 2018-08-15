#include "pixel_light.h"
#include <thread>
#include <imgui.h>
#include <imgui_impl_glfw_gl3.h>
#include <GLFW/glfw3.h>
#include <vector>
#include <opencv2/opencv.hpp>


std::vector<float> fit_poly(const std::vector<Eigen::Vector2f> & data)
{
    Eigen::MatrixXf A = Eigen::MatrixXf::Random(data.size(), data.size());
    Eigen::VectorXf b = Eigen::VectorXf::Random(data.size());
    for (size_t i = 0; i < data.size(); ++i)
    {
        b(i) = data[i].y();
        float x = 1.0f;
        for (size_t j = 0; j < data.size(); ++j)
        {
            A(i, j) = x;
            x *= data[i].x();
        }
    }
    Eigen::VectorXf x = A.jacobiSvd(Eigen::ComputeThinU | Eigen::ComputeThinV).solve(b);
    std::vector<float> ret(data.size());
    memcpy(ret.data(), x.data(), data.size() * sizeof(float));
    return ret;
}


float eval_poly(float x, const std::vector<float> & poly)
{
    float ret = 0;
    float xx = 1.0f;
    for (auto c : poly)
    {
        ret += xx * c;
        xx *= x;
    }
    return ret;
}


namespace pl
{
    PixelLight::PixelLight(int argc, const char * argv[])
    {
        m_app_cfg_data = m_app_cfg.getCfg();

        m_window.reset(new Window(1600, 900));
        napalm::GLSharedInfo window_data;
        m_window->getWindowData(window_data);
        auto * platforms_and_devices = napalm::getPlatformAndDeviceInfo("OpenCL");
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

        //m_fie_loader.reset(new rl::RawFileLoader());
        //m_fie_loader->open(argv[1], m_ctx);

        /// command pipe initialization
        {
            m_debayer.reset(new cmd::Debayer(*m_ctx));
            m_hsv_correction.reset(new cmd::HSVCorrection(*m_ctx));
            m_tone_mapping.reset(new cmd::ToneMapping(*m_ctx));
            m_command_pipe.reset(new au::CommandPipe());
            m_command_pipe->m_command_pipe.push_back(m_debayer.get());
            m_command_pipe->m_command_pipe.push_back(m_hsv_correction.get());
            m_command_pipe->m_command_pipe.push_back(m_tone_mapping.get());
        }


        ///set latest dir
        m_ui.file_browser.setCurrentDirectory(
            m_app_cfg_data.user_directories.open_directory
        );
    }

    PixelLight::~PixelLight()
    {
        /// get latest dir and save to config file
        m_app_cfg_data.user_directories.open_directory =
            m_ui.file_browser.getCurrentDirectory();
        m_app_cfg.setCfg(m_app_cfg_data);
        ///end config stuff

        ///destroy commands
        {
            m_debayer.reset();
            m_hsv_correction.reset();
            m_tone_mapping.reset();
        }

        napalm::destroyContext(m_ctx);
        m_window.reset();
    }
    void PixelLight::run()
    {

        cvl::ColorParameters color_params;
        color_params.exposure = m_user_cam_prof.exposure;
        color_params.shadows = m_user_cam_prof.shadows;
        color_params.color_temperature = m_user_cam_prof.color_temprature.temperature();
        color_params.color_tint = m_user_cam_prof.color_temprature.tint();

#if 0
        glBindTexture(GL_TEXTURE_2D, d_raw_img_linearized->getGLTextureID());
        GLint swizzleMask[] = { GL_RED, GL_RED, GL_RED, GL_ALPHA };
        glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, swizzleMask);
        glBindTexture(GL_TEXTURE_2D, 0);
#endif

        //cvl::TableF tone_table;
        bool se = false;
        bool save_image = false;

        std::shared_ptr<rl::RawFileLoader> selected_file;

        while (m_window->beginRender() && !se)
        {

            ImGui::Begin("stat");
            ImGui::Text("Application average %.3f ms/frame (%.1f FPS)",
                1000.0f / ImGui::GetIO().Framerate, ImGui::GetIO().Framerate);
            ImGui::End();
            
            {
                if (!selected_file)
                {
                    selected_file = m_ui.file_browser.update();
                    if (selected_file)
                    {
                        
                        //initProcess(selected_file);
                        
                        /// create memory for current img pipeline
                        createUpdateCommandPipe(selected_file);

                        color_params.exposure = m_user_cam_prof.exposure;
                        color_params.shadows = m_user_cam_prof.shadows;
                        color_params.color_temperature = 
                            m_user_cam_prof.color_temprature.temperature();
                        color_params.color_tint = 
                            m_user_cam_prof.color_temprature.tint();
                        m_processing_data.need_processing = true;
                        /// update app config data
                        m_app_cfg_data.user_directories.opened_files.push_back(
                            m_ui.file_browser.getSelectedFilePath());
                    }
                    
                }
                else
                {
                    process(color_params.color_temperature, 
                        color_params.color_tint, 
                        color_params.exposure, 
                        color_params.shadows, 
                        m_user_cam_prof.shadow_scale,
                        m_user_cam_prof.gain,
                        m_processing_data.cam_prof);

                    m_processing_data.need_processing = false;

                    {
                        auto tex_id = m_processing_data.latest->getGLTextureID();
                        //auto tex_id = m_processing_data.d_rgba_img_demosaiced->getGLTextureID();
                        
                        m_ui.preview_window.updateUI(tex_id);
                    }
                    bool color_params_changed = false;
                    {
                        color_params_changed = m_ui.color_settings.update(color_params, m_user_cam_prof.tone_table);
                        if (color_params_changed)
                        {
                            cvl::calculateLookUpTable(color_params.tone_control_points,
                                m_user_cam_prof.tone_table);

                            //update tone table
                            {
                                auto & d_tone_mapping_table = m_tone_mapping->getParams().d_tone_mapping_table;
                                if (!d_tone_mapping_table ||
                                    d_tone_mapping_table->img_size.x != m_user_cam_prof.tone_table.width)
                                {
                                    m_tone_mapping->getParams().d_tone_mapping_table.reset(
                                        m_ctx->createImg(
                                            napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_INTENSITY, napalm::DATA_TYPE_FLOAT, napalm::IMAGE_TYPE_IMAGE1D),
                                            napalm::ImgRegion(m_user_cam_prof.tone_table.width)));
                                }
                                d_tone_mapping_table->write(
                                    m_user_cam_prof.tone_table.data(), napalm::SYNC_MODE_ASYNC);
                            }
                            m_processing_data.need_processing = true;
                            m_user_cam_prof.exposure = color_params.exposure;
                            m_user_cam_prof.shadows = color_params.shadows;
                        }
                    }
                }
            }
            m_ctx->finish(0);
            m_window->render();
            if (ImGui::IsKeyPressed(GLFW_KEY_ESCAPE))
                se = true;
        }
    }

    void PixelLight::process(float color_temp, float color_tint, float exposure, float shadows,
        float shadow_scale,
        float gain, const cvl::CameraProfile & cam_prof)
    {

        if (m_processing_data.need_processing)
        {
            m_user_cam_prof.updateCameraProfile(cam_prof, 
                *m_ctx, gain,
                shadow_scale, cvl::ColorTemperature(color_temp, color_tint),
                exposure, shadows);
            {

                //hue sat map update
                auto & hsv_params = m_hsv_correction->getParams();
                auto & d_hue_sat_map_correction = hsv_params.d_hue_sat_map_corr;
                if (!cam_prof.hue_sat_map.empty())
                {
                    if (!m_hsv_correction->getParams().d_hue_sat_map_corr ||
                        d_hue_sat_map_correction->img_size.x != m_user_cam_prof.hue_sat_map_I.sat_divisions ||
                        d_hue_sat_map_correction->img_size.y != m_user_cam_prof.hue_sat_map_I.hue_divisions ||
                        d_hue_sat_map_correction->img_size.z != m_user_cam_prof.hue_sat_map_I.val_divisions)
                    {
                        d_hue_sat_map_correction.reset(m_ctx->createImg(
                            napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_FLOAT, napalm::IMAGE_TYPE_IMAGE3D),
                            napalm::ImgRegion(m_user_cam_prof.hue_sat_map_I.sat_divisions,
                                              m_user_cam_prof.hue_sat_map_I.hue_divisions,
                                              m_user_cam_prof.hue_sat_map_I.val_divisions)));
                    }
                    d_hue_sat_map_correction->write(
                        m_user_cam_prof.hue_sat_map_I.deltas.data(), napalm::SYNC_MODE_ASYNC);
                }
                hsv_params.black = m_user_cam_prof.black;
                hsv_params.min_black = m_user_cam_prof.black;
                hsv_params.white = m_user_cam_prof.white;
            }

            ///tone mapping
            {
                auto & tone_params = m_tone_mapping->getParams();
                tone_params.tone_exposure = m_user_cam_prof.calc_exposure;
            }

            //color_tint = user_cam_prof.color_temprature.tint();
            //Eigen::Matrix3f T_sRGB_cam = (T_sRGB_XYZ_D50 * T_XYZ_D50_Cam).transpose();
            Eigen::Matrix3f T_RGB_cam = (m_user_cam_prof.T_RGB_Cam).transpose();
            Eigen::Matrix3f T_FINAL_RGB = (m_user_cam_prof.T_Final_RGB).transpose();
            m_hsv_correction->getParams().d_RGB_cam->write(T_RGB_cam.data(), napalm::SYNC_MODE_ASYNC);
            m_tone_mapping->getParams().d_Final_RGB->write(T_FINAL_RGB.data(), napalm::SYNC_MODE_ASYNC);
            //std::cout << T_RGB_cam << std::endl;
            m_ctx->finish(0);
            //linearization (black level and intensity normalization)
            //mapping gl shared objects
            //m_processing_data.d_raw_img_linearized->mapGLImage();
            for (int i = 0; i < 2; ++i)
                m_processing_data.rgba_img[i].d_img->mapGLImage();

            m_hsv_correction->execute();
            m_tone_mapping->execute();
            //unmapping gl shared resources
            //m_processing_data.d_raw_img_linearized->unmapGLImage();
            for (int i = 0; i < 2; ++i)
                m_processing_data.rgba_img[i].d_img->unmapGLImage();

            m_processing_data.latest = m_processing_data.rgba_img[1].d_img.get();
            
        }
    }
    void PixelLight::createUpdateCommandPipe(std::shared_ptr<rl::RawFileLoader>& loader)
    {
        loader->open(m_ctx);
        const auto & raw_img = loader->getRawImage();
        auto & prof = raw_img.camera_profiles[0];
        m_processing_data.cam_prof = prof;
        if (raw_img.has_cam_neutral)
        {
            m_user_cam_prof.xy_white = cvl::cameraNeutralToXy(raw_img.camera_neutral,
                                                              prof.T_ColorMatrices[0],
                                                              prof.T_ColorMatrices[1],
                                                              prof.calibration_temperatures[0],
                                                              prof.calibration_temperatures[1]);
        }
        else
        {
            m_user_cam_prof.xy_white = Eigen::Vector2f(0.33242f, 0.34743f);
        }

        {
            m_user_cam_prof.updateCameraProfile(prof, *m_ctx, raw_img.stage3_gain,
                                                raw_img.shadow_scale, m_user_cam_prof.xy_white,
                                                m_user_cam_prof.exposure, m_user_cam_prof.shadows);
            //hue sat map update
            auto & d_hue_sat_map_correction = m_hsv_correction->getParams().d_hue_sat_map_corr;
            if (!prof.hue_sat_map.empty())
            {
                if (!m_hsv_correction->getParams().d_hue_sat_map_corr ||
                    d_hue_sat_map_correction->img_size.x != m_user_cam_prof.hue_sat_map_I.sat_divisions ||
                    d_hue_sat_map_correction->img_size.y != m_user_cam_prof.hue_sat_map_I.hue_divisions ||
                    d_hue_sat_map_correction->img_size.z != m_user_cam_prof.hue_sat_map_I.val_divisions)
                {
                    d_hue_sat_map_correction.reset(m_ctx->createImg(
                        napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_FLOAT, napalm::IMAGE_TYPE_IMAGE3D),
                        napalm::ImgRegion(m_user_cam_prof.hue_sat_map_I.sat_divisions,
                                          m_user_cam_prof.hue_sat_map_I.hue_divisions,
                                          m_user_cam_prof.hue_sat_map_I.val_divisions)));
                }
                d_hue_sat_map_correction->write(
                    m_user_cam_prof.hue_sat_map_I.deltas.data(), napalm::SYNC_MODE_ASYNC);
            }
            //tonecurv
            //if (!m_tone_mapping->getParams().d_tone_mapping_table)
            {
                m_user_cam_prof.tone_table.width = int(cvl::getDefaultToneTableSize() / sizeof(float));
                m_user_cam_prof.tone_table.table_data.resize(m_user_cam_prof.tone_table.width);
                m_user_cam_prof.tone_table.height = 1;
                memcpy(m_user_cam_prof.tone_table.data(), 
                       cvl::getDefaultToneTableData(), m_user_cam_prof.tone_table.width * sizeof(float));
                auto & d_tone_mapping_table = m_tone_mapping->getParams().d_tone_mapping_table;
                if (!d_tone_mapping_table || 
                    d_tone_mapping_table->img_size.x != m_user_cam_prof.tone_table.width)
                {
                    m_tone_mapping->getParams().d_tone_mapping_table.reset(
                        m_ctx->createImg(
                            napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_INTENSITY, napalm::DATA_TYPE_FLOAT, napalm::IMAGE_TYPE_IMAGE1D),
                            napalm::ImgRegion(m_user_cam_prof.tone_table.width)));
                }
                d_tone_mapping_table->write(
                    m_user_cam_prof.tone_table.data(), napalm::SYNC_MODE_ASYNC);
            }
        }

        {
            ///hsv parameters
            cmd::HSVCorrection::Params & hsv_params = m_hsv_correction->getParams();
            m_ui.preview_window.updateImage(
                Eigen::Vector2i(raw_img.linearization_info.active_area.w,
                                raw_img.linearization_info.active_area.h)
            );


            if (!hsv_params.d_T_Sensor_Preview)
                hsv_params.d_T_Sensor_Preview.reset(
                    m_ctx->createBuffer(3 * 3 * sizeof(float),
                                        napalm::MEM_FLAG_READ_ONLY));
            Eigen::Matrix3f T_Sensor_Preview = m_ui.preview_window.T_Sensor_Preview().transpose(); /// because column order
            hsv_params.d_T_Sensor_Preview->write(
                T_Sensor_Preview.data(), napalm::SYNC_MODE_ASYNC);

            hsv_params.d_RGB_cam.reset(
                m_ctx->createBuffer(3 * 3 * sizeof(float),
                                    napalm::MEM_FLAG_READ_ONLY));

            Eigen::Matrix3f T_RGB_cam = m_user_cam_prof.T_RGB_Cam.transpose();
            hsv_params.d_RGB_cam->write(T_RGB_cam.data(), napalm::SYNC_MODE_ASYNC);

            
            if (prof.look_table && prof.id != m_user_cam_prof.user_prof_id)
            {
                auto & lt = prof.look_table;
                if (!hsv_params.d_look_table2 ||
                    hsv_params.d_look_table2->img_size.x != lt->sat_divisions ||
                    hsv_params.d_look_table2->img_size.y != lt->hue_divisions ||
                    hsv_params.d_look_table2->img_size.z != lt->val_divisions)
                {
                    hsv_params.d_look_table2.reset(m_ctx->createImg(
                        napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_FLOAT, napalm::IMAGE_TYPE_IMAGE3D),
                        napalm::ImgRegion(lt->sat_divisions, lt->hue_divisions, lt->val_divisions)));
                }
                hsv_params.d_look_table2->write(lt->deltas.data());
            }
            hsv_params.black = m_user_cam_prof.black;
            hsv_params.min_black = m_user_cam_prof.white;
            hsv_params.white = m_user_cam_prof.black;
}
        ///tone mapping setting
        {
            auto & tone_params = m_tone_mapping->getParams();
            tone_params.d_Final_RGB.reset(
                m_ctx->createBuffer(3 * 3 * sizeof(float),
                                    napalm::MEM_FLAG_READ_ONLY));
            Eigen::Matrix3f T_FINAL_RGB = m_user_cam_prof.T_Final_RGB.transpose();
            tone_params.d_Final_RGB->write(T_FINAL_RGB.data(), napalm::SYNC_MODE_ASYNC);
            tone_params.tone_exposure = m_user_cam_prof.calc_exposure;
        }
        
        /// debayer parameters
        {
            auto & debayer_params = m_debayer->getParams();

            if (!raw_img.linearization_info.linearization_table.empty())
                debayer_params.d_lut.reset(
                    m_ctx->createBuffer(
                        raw_img.linearization_info.linearization_table.size() * 2,
                        napalm::MEM_FLAG_READ_ONLY,
                        (void*)raw_img.linearization_info.linearization_table.data())
                );

            if (!raw_img.mosaic_info.color_table.empty())
            {
                debayer_params.d_bayer_pattern_matrix.reset(m_ctx->createBuffer(
                    raw_img.mosaic_info.color_table.table_data.size(),
                    napalm::MEM_FLAG_READ_ONLY | napalm::MEM_FLAG_USE_HOST_PTR,
                    (void*)raw_img.mosaic_info.color_table.data()));
            }

            //Eigen::Matrix3f T_sRGB_cam = (T_sRGB_XYZ_D50 * T_XYZ_D50_Cam).transpose();
            debayer_params.linearize_info = raw_img.linearization_info;
            debayer_params.mosaic_info = raw_img.mosaic_info;
        } /// end debayer parameters

        /// memory allocation for the pipeline
        m_processing_data.raw_img.d_img.reset(m_ctx->createImg(
            napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R,
                              raw_img.mosaic_info.data_format),
            napalm::ImgRegion(raw_img.bounds.w, raw_img.bounds.h),
            napalm::MEM_FLAG_READ_WRITE));
        
        /// setting input and output for every module
        {
            m_debayer->setInOut(&m_processing_data.raw_img,
                               &m_processing_data.rgba_img_demosaiced);
            m_hsv_correction->setInOut(&m_processing_data.rgba_img_demosaiced,
                                      &m_processing_data.rgba_img[0]);
            m_tone_mapping->setInOut(&m_processing_data.rgba_img[0],
                                    &m_processing_data.rgba_img[1]);
        }
        
        ///upload rdata
        m_processing_data.raw_img.d_img->write(raw_img.img_data, napalm::SYNC_MODE_ASYNC);


        m_processing_data.d_raw_img_linearized.reset(m_ctx->createImg(
            napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R,
                              raw_img.mosaic_info.data_format),
            napalm::ImgRegion(raw_img.linearization_info.active_area.w,
                              raw_img.linearization_info.active_area.h),
            napalm::MEM_FLAG_READ_WRITE | napalm::MEM_FLAG_CREATE_GL_SHARED));
        m_debayer->setLinearizedImage(m_processing_data.d_raw_img_linearized.get());

        m_processing_data.rgba_img_demosaiced.d_img.reset(m_ctx->createImg(
            napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA,
                              raw_img.mosaic_info.data_format),
            napalm::ImgRegion(raw_img.linearization_info.active_area.w,
                              raw_img.linearization_info.active_area.h),
            napalm::MEM_FLAG_READ_WRITE | napalm::MEM_FLAG_CREATE_GL_SHARED));

        /// preview size
        Eigen::Vector2i prev_size = m_ui.preview_window.getPreviewSize();
        for (int i = 0; i < 2; ++i)
        {
            m_processing_data.rgba_img[i].d_img.reset(m_ctx->createImg(
                napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA,
                                  raw_img.mosaic_info.data_format),
                napalm::ImgRegion(prev_size.x(),
                                  prev_size.y()),
                napalm::MEM_FLAG_READ_WRITE | napalm::MEM_FLAG_CREATE_GL_SHARED));
        }


        m_user_cam_prof.gain = raw_img.stage3_gain;
        m_user_cam_prof.shadow_scale = raw_img.shadow_scale;
       

        /// finish operations
        m_ctx->finish(0);


        /// running debayer algorithm
        m_processing_data.d_raw_img_linearized->mapGLImage();
        ///not needed to be gl shared image, fix it later
        m_processing_data.rgba_img_demosaiced.d_img->mapGLImage();
        m_debayer->execute();
        //m_processing_data.d_raw_img_linearized->unmapGLImage();
        //m_processing_data.rgba_img_demosaiced.d_img->unmapGLImage();
    }
}



int main(int argc, const char * argv[])
{
    pl::PixelLight pl(argc, argv);
    pl.run();
}



