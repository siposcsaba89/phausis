#include "pixel_light.h"
#include <thread>
#include <imgui.h>
#include <imgui_impl_glfw_gl3.h>
#include <GLFW/glfw3.h>
#include <vector>
#include <opencv2/opencv.hpp>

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

        m_fie_loader.reset(new rl::RawFileLoader());
        m_fie_loader->open(argv[1], m_ctx);
    }

    PixelLight::~PixelLight()
    {
        napalm::destroyContext(m_ctx);
        m_window.reset();
    }
    void PixelLight::run()
    {
        //m_window->beginRender();
        
        const auto & raw_img = m_fie_loader->getRawImage();
        napalm::Img * d_raw_img = nullptr;
        napalm::Buffer * d_lut = nullptr;
        napalm::Buffer * d_bayer_pattern_matrix = nullptr;
        napalm::Buffer * d_RGB_cam = m_ctx->createBuffer(3 * 3 * sizeof(float),
            napalm::MEM_FLAG_READ_ONLY);
        napalm::Buffer * d_Final_RGB = m_ctx->createBuffer(3 * 3 * sizeof(float),
            napalm::MEM_FLAG_READ_ONLY);


        napalm::Img * d_raw_img_linearized = nullptr;
        napalm::Img * d_rgba_img = nullptr;
        if (!raw_img.linearization_info.linearization_table.empty())
            d_lut = m_ctx->createBuffer(raw_img.linearization_info.linearization_table.size() * 2,
                napalm::MEM_FLAG_READ_ONLY | napalm::MEM_FLAG_USE_HOST_PTR,
                (void*)raw_img.linearization_info.linearization_table.data());

        switch (raw_img.mosaic_info.data_format)
        {
        case cvl::MosaicInfo::DATA_FORMAT_UINT16:
            d_raw_img = m_ctx->createImg(
                napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R,
                napalm::DATA_TYPE_UNORM_INT16),
                napalm::ImgRegion(raw_img.bounds.w, raw_img.bounds.h), 
                napalm::MEM_FLAG_READ_WRITE);

            d_raw_img_linearized = m_ctx->createImg(
                napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R,
                    napalm::DATA_TYPE_UNORM_INT16),
                napalm::ImgRegion(raw_img.linearization_info.active_area.w, 
                    raw_img.linearization_info.active_area.h),
                napalm::MEM_FLAG_READ_WRITE | napalm::MEM_FLAG_CREATE_GL_SHARED);

            d_rgba_img = m_ctx->createImg(
                napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA,
                    napalm::DATA_TYPE_UNORM_INT16),
                napalm::ImgRegion(raw_img.linearization_info.active_area.w,
                    raw_img.linearization_info.active_area.h),
                napalm::MEM_FLAG_READ_WRITE | napalm::MEM_FLAG_CREATE_GL_SHARED);
            break;
        case cvl::MosaicInfo::DATA_FORMAT_UINT8:
            d_raw_img = m_ctx->createImg(
                napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R,
                napalm::DATA_TYPE_UNORM_INT8),
                napalm::ImgRegion(raw_img.bounds.w, raw_img.bounds.h),
                napalm::MEM_FLAG_READ_WRITE);
            d_raw_img_linearized = m_ctx->createImg(
                napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R,
                    napalm::DATA_TYPE_UNORM_INT8),
                napalm::ImgRegion(raw_img.linearization_info.active_area.w,
                    raw_img.linearization_info.active_area.h),
                napalm::MEM_FLAG_READ_WRITE | napalm::MEM_FLAG_CREATE_GL_SHARED);
            d_rgba_img = m_ctx->createImg(
                napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA,
                    napalm::DATA_TYPE_UNORM_INT8),
                napalm::ImgRegion(raw_img.linearization_info.active_area.w,
                    raw_img.linearization_info.active_area.h),
                napalm::MEM_FLAG_READ_WRITE | napalm::MEM_FLAG_CREATE_GL_SHARED);
            break;
        default:
            break;
        }
        //upload
        d_raw_img->write(raw_img.img_data, false);

        if (!raw_img.mosaic_info.color_table.empty())
        {
            d_bayer_pattern_matrix = m_ctx->createBuffer(raw_img.mosaic_info.color_table.size(),
                napalm::MEM_FLAG_READ_ONLY | napalm::MEM_FLAG_USE_HOST_PTR,
                (void*)raw_img.mosaic_info.color_table.data());

        }
        auto & cam_prof = raw_img.camera_profiles[0]; 
        static float color_temp = 5000;
        static float prev_temp = 5000;
        //const Eigen::Matrix3f * fm_data = cam_prof.T_FM.data();
        ////fm_data = nullptr;
        //Eigen::Matrix3f T_XYZ_D50_Cam = cvl::T_XYZ_D50_Cam(
        //    fm_data,
        //    //nullptr,
        //    cam_prof.T_AB,
        //    cam_prof.T_CC.data(),
        //    cam_prof.T_CM.data(),
        //    rl::illuminantToTemperature(cam_prof.calibration_illuminant[0]),
        //    rl::illuminantToTemperature(cam_prof.calibration_illuminant[1]),
        //    color_temp);

        //Eigen::Matrix3f T_sRGB_XYZ_D50;
        //T_sRGB_XYZ_D50 <<
        //    3.1338561f, -1.6168667f, -0.4906146f,
        //    -0.9787684f, 1.9161415f, 0.0334540f,
        //    0.0719453f, -0.2289914f, 1.4052427f;

        //Eigen::Matrix3f T_sRGB_cam = (T_sRGB_XYZ_D50 * T_XYZ_D50_Cam).transpose();
        Eigen::Matrix3f T_RGB_cam = (cam_prof.T_RGB_Cam).transpose();
        Eigen::Matrix3f T_FINAL_RGB = (cam_prof.T_Final_RGB).transpose();
        d_RGB_cam->write(T_RGB_cam.data());
        d_Final_RGB->write(T_FINAL_RGB.data());
        std::cout << T_RGB_cam << std::endl;



        //linearization (black level and intensity normalization)
        //mapping gl shared objects
        d_raw_img_linearized->mapGLImage();
        d_rgba_img->mapGLImage();
        cvl::linerize(m_ctx,
            d_raw_img,
            d_raw_img_linearized,
            raw_img.linearization_info,
            d_lut);
        //demosaic kernel
        cvl::demosaic(m_ctx,
            d_raw_img_linearized,
            d_rgba_img,
            raw_img.mosaic_info,
            d_bayer_pattern_matrix,
            d_RGB_cam,
            raw_img.camera_profiles[0].d_hue_sat_map_correction,
            (int32_t)raw_img.camera_profiles[0].hue_sat_map_I.hue_divisions,
            (int32_t)raw_img.camera_profiles[0].hue_sat_map_I.sat_divisions,
            (int32_t)raw_img.camera_profiles[0].hue_sat_map_I.val_divisions,
            cam_prof.white,
            cam_prof.black,
            cam_prof.black,
            raw_img.camera_profiles[0].d_look_table,
            (int32_t)raw_img.camera_profiles[0].look_table->hue_divisions,
            (int32_t)raw_img.camera_profiles[0].look_table->sat_divisions,
            (int32_t)raw_img.camera_profiles[0].look_table->val_divisions,
            raw_img.camera_profiles[0].calc_exposure,
            raw_img.camera_profiles[0].d_tone_mapping_table,
            raw_img.camera_profiles[0].tone_mapping_table_size,
            d_Final_RGB
            );
        //unmapping gl shared resources
        d_raw_img_linearized->unmapGLImage();
        d_rgba_img->unmapGLImage();
        
        glBindTexture(GL_TEXTURE_2D, d_raw_img_linearized->getGLTextureID());
        GLint swizzleMask[] = { GL_RED, GL_RED, GL_RED, GL_ALPHA };
        glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, swizzleMask);
        glBindTexture(GL_TEXTURE_2D, 0);

        bool se = false;
        while (m_window->beginRender() && !se)
        {

            ImGui::Begin("stat");
            ImGui::Text("Application average %.3f ms/frame (%.1f FPS)", 1000.0f / ImGui::GetIO().Framerate, ImGui::GetIO().Framerate);
            ImGui::End();
            
            {
                const float win_rat = d_raw_img_linearized->img_size.y / float(d_raw_img_linearized->img_size.x);
                ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, FLT_MAX), [](ImGuiSizeCallbackData * data) {
                    data->DesiredSize = ImVec2(data->DesiredSize.x, data->DesiredSize.x * *(float*)data->UserData);
                }, (void*)&win_rat);

                ImGui::Begin("Bayer");// , nullptr, ImVec2(400, 400 * win_rat));
                auto w_s = ImGui::GetContentRegionAvail();
                auto tex_id = d_raw_img_linearized->getGLTextureID();
                ImGui::Image(reinterpret_cast<ImTextureID>(size_t(tex_id)), w_s);


                ImGui::End();
            }
            {
                const float win_rat = d_rgba_img->img_size.y / float(d_rgba_img->img_size.x);
                ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, FLT_MAX), [](ImGuiSizeCallbackData * data) {
                    data->DesiredSize = ImVec2(data->DesiredSize.x, data->DesiredSize.x * *(float*)data->UserData);
                }, (void*)&win_rat);
                
                ImGui::Begin("Demosaiced");// , nullptr, ImVec2(400, 400 * win_rat));
                auto w_s = ImGui::GetContentRegionAvail();
                auto tex_id = d_rgba_img->getGLTextureID();
                ImGui::Image(reinterpret_cast<ImTextureID>(size_t(tex_id)), w_s);
                
                
                ImGui::End();
            }


            {
                ImGui::Begin("White Balance");
                ImGui::SliderFloat("Color Temperature", &color_temp, 2000.0f, 7500.0f);
                ImGui::End();
            }

            if (color_temp != prev_temp && false)
            {
                //Eigen::Matrix3f T_XYZ_D50_Cam = cvl::T_XYZ_D50_Cam(
                //    //cam_prof.T_FM.data(),
                //    fm_data,
                //    cam_prof.T_AB,
                //    cam_prof.T_CC.data(),
                //    cam_prof.T_CM.data(),
                //    rl::illuminantToTemperature(cam_prof.calibration_illuminant[0]),
                //    rl::illuminantToTemperature(cam_prof.calibration_illuminant[1]),
                //    color_temp);
                //
                //Eigen::Matrix3f T_sRGB_XYZ_D50;
                //T_sRGB_XYZ_D50 <<
                //    3.1338561f, -1.6168667f, -0.4906146f,
                //    -0.9787684f, 1.9161415f, 0.0334540f,
                //    0.0719453f, -0.2289914f, 1.4052427f;
                //
                //Eigen::Matrix3f T_sRGB_cam = (T_sRGB_XYZ_D50 * T_XYZ_D50_Cam).transpose();
                //Eigen::Matrix3f T_sRGB_cam = (T_sRGB_XYZ_D50 * T_XYZ_D50_Cam).transpose();

                //d_sRGB_cam->write(T_sRGB_cam.data());
                //std::cout << T_sRGB_cam << std::endl;



                //linearization (black level and intensity normalization)
                //mapping gl shared objects
                d_raw_img_linearized->mapGLImage();
                d_rgba_img->mapGLImage();
                cvl::linerize(m_ctx,
                    d_raw_img,
                    d_raw_img_linearized,
                    raw_img.linearization_info,
                    d_lut);
                //demosaic kernel
                cvl::demosaic(m_ctx,
                    d_raw_img_linearized,
                    d_rgba_img,
                    raw_img.mosaic_info,
                    d_bayer_pattern_matrix,
                    d_RGB_cam,
                    raw_img.camera_profiles[0].d_hue_sat_map_correction,
                    (int32_t)raw_img.camera_profiles[0].hue_sat_map_I.hue_divisions,
                    (int32_t)raw_img.camera_profiles[0].hue_sat_map_I.sat_divisions,
                    (int32_t)raw_img.camera_profiles[0].hue_sat_map_I.val_divisions,
                    cam_prof.white,
                    cam_prof.black,
                    cam_prof.black,
                    raw_img.camera_profiles[0].d_look_table,
                    (int32_t)raw_img.camera_profiles[0].look_table->hue_divisions,
                    (int32_t)raw_img.camera_profiles[0].look_table->sat_divisions,
                    (int32_t)raw_img.camera_profiles[0].look_table->val_divisions,
                    raw_img.camera_profiles[0].calc_exposure,
                    raw_img.camera_profiles[0].d_tone_mapping_table,
                    raw_img.camera_profiles[0].tone_mapping_table_size,
                    d_Final_RGB
                );
                //unmapping gl shared resources
                d_raw_img_linearized->unmapGLImage();
                d_rgba_img->unmapGLImage();
            }
            prev_temp = color_temp;
            m_window->render();
            if (ImGui::IsKeyPressed(GLFW_KEY_ESCAPE))
                se = true;

            //std::this_thread::sleep_for(std::chrono::milliseconds(30));
        }

        //cv::Mat rgb_mat(d_rgba_img->img_size.y, d_rgba_img->img_size.x,
        //    CV_16UC4);
        //d_rgba_img->read(rgb_mat.data);
        //cv::cvtColor(rgb_mat, rgb_mat, CV_RGBA2BGR);
        //cv::imwrite("d:/dfpd_demosai.png", rgb_mat);
        delete d_RGB_cam;
        delete d_Final_RGB;
        delete raw_img.camera_profiles[0].d_hue_sat_map_correction;
        delete d_raw_img;
        delete d_lut;
        delete d_bayer_pattern_matrix;
        delete d_raw_img_linearized;
        delete d_rgba_img;
    }
}



int main(int argc, const char * argv[])
{
    pl::PixelLight pl(argc, argv);
    pl.run();
}