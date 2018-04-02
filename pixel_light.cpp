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

        m_linearize.reset(new cvl::RGBLinearize(*m_ctx));
        m_hsv_correction.reset(new cvl::HSVCorrection(*m_ctx));
        m_tone_mapping.reset(new cvl::ToneMapping(*m_ctx));
    }

    PixelLight::~PixelLight()
    {
        napalm::destroyContext(m_ctx);
        m_window.reset();
    }
    void PixelLight::run()
    {

        float exposure = m_processing_data.exposure;
        float shadows = m_processing_data.shadows;
        float prev_exposure = m_processing_data.exposure;

        float prev_shadows = m_processing_data.shadows;

        float color_temp = m_processing_data.user_cam_prof.color_temprature.temperature();
        float color_tint = m_processing_data.user_cam_prof.color_temprature.tint();
        float prev_temp = 0;
        float prev_color_tint = 0;


#if 0
        glBindTexture(GL_TEXTURE_2D, d_raw_img_linearized->getGLTextureID());
        GLint swizzleMask[] = { GL_RED, GL_RED, GL_RED, GL_ALPHA };
        glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, swizzleMask);
        glBindTexture(GL_TEXTURE_2D, 0);
#endif

        cvl::gui::ToneSettingsData tone_params;
        
        bool se = false;
        bool save_image = false;
        bool tone_changed = false;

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
                    selected_file = m_file_browser.update();
                    if (selected_file)
                    {
                        initProcess(selected_file);
                        tone_params.tone_table = m_processing_data.user_cam_prof.tone_table;
                        exposure = m_processing_data.exposure;
                        shadows = m_processing_data.shadows;
                        prev_exposure = m_processing_data.exposure;

                        prev_shadows = m_processing_data.shadows;

                        color_temp = m_processing_data.user_cam_prof.color_temprature.temperature();
                        color_tint = m_processing_data.user_cam_prof.color_temprature.tint();

                    }
                    
                }
                else
                {
                    process(color_temp, color_tint, exposure, shadows, m_processing_data.shadow_scale,
                        m_processing_data.gain, m_processing_data.cam_prof);

                    m_processing_data.need_processing = false;

                    {
                        ImGui::Begin("White Balance");
                        ImGui::SliderFloat("Color Temperature", &color_temp, 2000.0f, 7500.0f);
                        ImGui::SliderFloat("Color tint", &color_tint, -100.0f, 100.0f);
                        ImGui::SliderFloat("Exposure", &exposure, -10.0f, 10.0f);
                        ImGui::SliderFloat("Shadows", &shadows, -100.0f, 100.0f);
                        ImGui::End();
                    }
                    {
                        const float win_rat = m_processing_data.latest->img_size.y / 
                            float(m_processing_data.latest->img_size.x);
                        ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, FLT_MAX), [](ImGuiSizeCallbackData * data) {
                            data->DesiredSize = ImVec2(data->DesiredSize.x, data->DesiredSize.x * *(float*)data->UserData);
                        }, (void*)&win_rat);

                        ImGui::Begin("Demosaiced");// , nullptr, ImVec2(400, 400 * win_rat));
                        auto w_s = ImGui::GetContentRegionAvail();
                        auto tex_id = m_processing_data.latest->getGLTextureID();
                        ImGui::Image(reinterpret_cast<ImTextureID>(size_t(tex_id)), w_s);

                        ImGui::End();
                    }
                    bool tone_changed = false;
                    {
                        tone_changed = m_tone_settings.update(tone_params);
                        if (tone_changed)
                            m_processing_data.user_cam_prof.updateToneTable(*m_ctx, tone_params.tone_table);
                    }
                    if (color_temp != prev_temp || color_tint != prev_color_tint ||
                        prev_exposure != exposure ||
                        prev_shadows != shadows || tone_changed)
                    {
                        m_processing_data.need_processing = true;
                        m_processing_data.exposure = exposure;
                        m_processing_data.shadows = shadows;
                    }

                    prev_temp = color_temp;
                    prev_color_tint = color_tint;
                    prev_shadows = shadows;
                    prev_exposure = exposure;
                    std::cout << "selected!!!!" << std::endl;
                }
            }
            



            m_window->render();
            if (ImGui::IsKeyPressed(GLFW_KEY_ESCAPE))
                se = true;
        }
    }
    void PixelLight::initProcess(std::shared_ptr<rl::RawFileLoader>& loader)
    {
        loader->open(m_ctx);
        const auto & raw_img = loader->getRawImage();
        auto & prof = raw_img.camera_profiles[0];

        if (raw_img.has_cam_neutral)
        {
            m_processing_data.user_cam_prof.xy_white = cvl::cameraNeutralToXy(raw_img.camera_neutral,
                prof.T_ColorMatrices[0],
                prof.T_ColorMatrices[1],
                prof.calibration_temperatures[0],
                prof.calibration_temperatures[1]);
        }
        
        { 
            m_processing_data.user_cam_prof.xy_white = Eigen::Vector2f(0.33242f, 0.34743f);
        }

        m_processing_data.user_cam_prof.updateCameraProfile(prof, *m_ctx, raw_img.stage3_gain,
            raw_img.shadow_scale, m_processing_data.user_cam_prof.xy_white,
            m_processing_data.exposure, m_processing_data.shadows);


        m_processing_data.d_RGB_cam.reset(
            m_ctx->createBuffer(3 * 3 * sizeof(float),
                napalm::MEM_FLAG_READ_ONLY));
        m_processing_data.d_Final_RGB.reset(
            m_ctx->createBuffer(3 * 3 * sizeof(float),
                napalm::MEM_FLAG_READ_ONLY));

        if (!raw_img.linearization_info.linearization_table.empty())
            m_processing_data.d_lut.reset(m_ctx->createBuffer(raw_img.linearization_info.linearization_table.size() * 2,
                napalm::MEM_FLAG_READ_ONLY | napalm::MEM_FLAG_USE_HOST_PTR,
                (void*)raw_img.linearization_info.linearization_table.data()));

        m_processing_data.d_raw_img.reset(m_ctx->createImg(
            napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R,
                raw_img.mosaic_info.data_format),
            napalm::ImgRegion(raw_img.bounds.w, raw_img.bounds.h),
            napalm::MEM_FLAG_READ_WRITE));

        m_processing_data.d_raw_img_linearized.reset(m_ctx->createImg(
            napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R,
                raw_img.mosaic_info.data_format),
            napalm::ImgRegion(raw_img.linearization_info.active_area.w,
                raw_img.linearization_info.active_area.h),
            napalm::MEM_FLAG_READ_WRITE | napalm::MEM_FLAG_CREATE_GL_SHARED));

        for (int i = 0; i < 3; ++i)
        {
            m_processing_data.d_rgba_img[i].reset(m_ctx->createImg(
                napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA,
                    raw_img.mosaic_info.data_format),
                napalm::ImgRegion(raw_img.linearization_info.active_area.w,
                    raw_img.linearization_info.active_area.h),
                napalm::MEM_FLAG_READ_WRITE | napalm::MEM_FLAG_CREATE_GL_SHARED));
        }


        //upload
        m_processing_data.d_raw_img->write(raw_img.img_data, false);

        if (!raw_img.mosaic_info.color_table.empty())
        {
            m_processing_data.d_bayer_pattern_matrix.reset(m_ctx->createBuffer(
                raw_img.mosaic_info.color_table.table_data.size(),
                napalm::MEM_FLAG_READ_ONLY | napalm::MEM_FLAG_USE_HOST_PTR,
                (void*)raw_img.mosaic_info.color_table.data()));

        }

        //Eigen::Matrix3f T_sRGB_cam = (T_sRGB_XYZ_D50 * T_XYZ_D50_Cam).transpose();
        Eigen::Matrix3f T_RGB_cam = (m_processing_data.user_cam_prof.T_RGB_Cam).transpose();
        Eigen::Matrix3f T_FINAL_RGB = (m_processing_data.user_cam_prof.T_Final_RGB).transpose();
        m_processing_data.d_RGB_cam->write(T_RGB_cam.data(), false);
        m_processing_data.d_Final_RGB->write(T_FINAL_RGB.data(), false);
        m_processing_data.linearization_info = raw_img.linearization_info;
        m_processing_data.mosaic_info = raw_img.mosaic_info;
        m_processing_data.gain = raw_img.stage3_gain;
        m_processing_data.shadow_scale = raw_img.shadow_scale;
        m_processing_data.cam_prof = raw_img.camera_profiles[0];
    }
    void PixelLight::process(float color_temp, float color_tint, float exposure, float shadows,
        float shadow_scale,
        float gain, const cvl::CameraProfile & cam_prof)
    {

        if (m_processing_data.need_processing)
        {
            m_processing_data.user_cam_prof.updateCameraProfile(cam_prof, 
                *m_ctx, gain,
                shadow_scale, cvl::ColorTemperature(color_temp, color_tint),
                exposure, shadows);
            //color_tint = user_cam_prof.color_temprature.tint();
            //Eigen::Matrix3f T_sRGB_cam = (T_sRGB_XYZ_D50 * T_XYZ_D50_Cam).transpose();
            Eigen::Matrix3f T_RGB_cam = (m_processing_data.user_cam_prof.T_RGB_Cam).transpose();
            Eigen::Matrix3f T_FINAL_RGB = (m_processing_data.user_cam_prof.T_Final_RGB).transpose();
            m_processing_data.d_RGB_cam->write(T_RGB_cam.data(), false);
            m_processing_data.d_Final_RGB->write(T_FINAL_RGB.data(), false);
            //std::cout << T_RGB_cam << std::endl;

            //linearization (black level and intensity normalization)
            //mapping gl shared objects
            m_processing_data.d_raw_img_linearized->mapGLImage();
            for (int i = 0; i < 3; ++i)
                m_processing_data.d_rgba_img[i]->mapGLImage();


            (*m_linearize)(
                m_processing_data.d_raw_img.get(),
                m_processing_data.d_raw_img_linearized.get(),
                m_processing_data.linearization_info,
                m_processing_data.d_lut.get(),
                m_processing_data.d_rgba_img[0].get(),
                m_processing_data.mosaic_info,
                cvl::DEMOSAIC_METHOD_DFPD,
                m_processing_data.d_bayer_pattern_matrix.get(),
                0);
            (*m_hsv_correction)(
                m_processing_data.d_rgba_img[0].get(),
                m_processing_data.d_rgba_img[1].get(),
                m_processing_data.d_RGB_cam.get(),
                m_processing_data.user_cam_prof.d_hue_sat_map_correction.get(),
                m_processing_data.user_cam_prof.white,
                m_processing_data.user_cam_prof.black,
                m_processing_data.user_cam_prof.black,
                m_processing_data.user_cam_prof.d_look_table.get(),
                0);
            (*m_tone_mapping)(
                m_processing_data.d_rgba_img[1].get(),
                m_processing_data.d_rgba_img[2].get(),
                m_processing_data.user_cam_prof.calc_exposure,
                m_processing_data.user_cam_prof.d_tone_mapping_table.get(),
                //user_cam_prof.d_tone_mapping_table->img_size.x,
                m_processing_data.d_Final_RGB.get()
            );

            //unmapping gl shared resources
            m_processing_data.d_raw_img_linearized->unmapGLImage();
            for (int i = 0; i < 3; ++i)
                m_processing_data.d_rgba_img[i]->unmapGLImage();

            m_processing_data.latest = m_processing_data.d_rgba_img[2].get();

        }
    }
}



int main(int argc, const char * argv[])
{
    pl::PixelLight pl(argc, argv);
    pl.run();
}



