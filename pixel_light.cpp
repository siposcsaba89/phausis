#include "pixel_light.h"
#include <thread>
#include <imgui.h>
#include <imgui_impl_glfw_gl3.h>
#include <GLFW/glfw3.h>
#include <vector>
#include <opencv2/opencv.hpp>
#include <CVLight/rgb_linearize.h>
#include <CVLight/hue_sat_map_correction.h>
#include <CVLight/tone_mapping.h>

// NB: You can use math functions/operators on ImVec2 if you #define IMGUI_DEFINE_MATH_OPERATORS and #include "imgui_internal.h"
// Here we only declare simple +/- operators so others don't leak into the demo code.
static inline ImVec2 operator+(const ImVec2& lhs, const ImVec2& rhs) { return ImVec2(lhs.x + rhs.x, lhs.y + rhs.y); }
static inline ImVec2 operator-(const ImVec2& lhs, const ImVec2& rhs) { return ImVec2(lhs.x - rhs.x, lhs.y - rhs.y); }




Eigen::Vector2f imvec2eigen(const ImVec2 & v)
{
    return Eigen::Vector2f(v.x, v.y);
}

ImVec2 eigen2imvec(const Eigen::Vector2f & v)
{
    return ImVec2(v.x(), v.y());
}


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

std::vector<float> split_spline(const std::vector<Eigen::Vector2f> & data)
{
    // This code computes the unique curve such that:
    //		It is C0, C1, and C2 continuous
    //		The second derivative is zero at the end points

    int count = (int)data.size();

    assert(count >= 2, "Too few points");

    int start = 0;
    int end = count;

    float A = data[start + 1].x() - data[start].x();
    float B = (data[start + 1].y() - data[start].y()) / A;

    std::vector<float> S;
    S.resize(count);

    S[start] = B;

    int j;

    // Slopes here are a weighted average of the slopes
    // to each of the adjcent control points.

    for (j = start + 2; j < end; ++j)
    {

        float C = data[j].x() - data[j - 1].x();
        float D = (data[j].y() - data[j - 1].y()) / C;

        S[j - 1] = (B * C + D * A) / (A + C);

        A = C;
        B = D;

    }

    S[end - 1] = 2.0 * B - S[end - 2];
    S[start] = 2.0 * S[start] - S[start + 1];

    if ((end - start) > 2)
    {

        std::vector<float> E;
        std::vector<float> F;
        std::vector<float> G;

        E.resize(count);
        F.resize(count);
        G.resize(count);

        F[start] = 0.5;
        E[end - 1] = 0.5;
        G[start] = 0.75 * (S[start] + S[start + 1]);
        G[end - 1] = 0.75 * (S[end - 2] + S[end - 1]);

        for (j = start + 1; j < end - 1; ++j)
        {

            A = (data[j + 1].x() - data[j - 1].x()) * 2.0;

            E[j] = (data[j + 1].x() - data[j].x()) / A;
            F[j] = (data[j].x() - data[j - 1].x()) / A;
            G[j] = 1.5f * S[j];

        }

        for (j = start + 1; j < end; ++j)
        {

            A = 1.0 - F[j - 1] * E[j];

            if (j != end - 1) F[j] /= A;

            G[j] = (G[j] - G[j - 1] * E[j]) / A;

        }

        for (j = end - 2; j >= start; --j)
            G[j] = G[j] - F[j] * G[j + 1];

        for (j = start; j < end; ++j)
            S[j] = G[j];

    }
    return S;
}

inline float EvaluateSplineSegment(
    float x,
    float x0,
    float y0,
    float s0,
    float x1,
    float y1,
    float s1)
{

    float A = x1 - x0;

    float B = (x - x0) / A;

    float C = (x1 - x) / A;

    float D = ((y0 * (2.0 - C + B) + (s0 * A * B)) * (C * C)) +
        ((y1 * (2.0 - B + C) - (s1 * A * C)) * (B * B));

    return D;

}


float eval_spline_segment(const std::vector<float> & S, 
    const std::vector<Eigen::Vector2f> & data,
    float x)
{
    int count = (int)S.size();

    // Check for off each end of point list.

    if (x <= data[0].x())
        return data[0].y();

    if (x >= data[count - 1].x())
        return data[count - 1].y();

    // Binary search for the index.

    int lower = 1;
    int upper = count - 1;

    while (upper > lower)
    {

        int mid = (lower + upper) >> 1;

        if (x == data[mid].x())
        {
            return data[mid].y();
        }

        if (x > data[mid].x())
            lower = mid + 1;
        else
            upper = mid;

    }

    assert(upper == lower, "Binary search error in point list");

    int j = lower;

    // X [j - 1] < x <= X [j]
    // A is the distance between the X [j] and X [j - 1]
    // B and C describe the fractional distance to either side. B + C = 1.

    // We compute a cubic spline between the two points with slopes
    // S[j-1] and S[j] at either end. Specifically, we compute the 1-D Bezier
    // with control values:
    //
    //		Y[j-1], Y[j-1] + S[j-1]*A, Y[j]-S[j]*A, Y[j]

    return EvaluateSplineSegment(x,
        data[j - 1].x(),
        data[j - 1].y(),
        S[j - 1],
        data[j].x(),
        data[j].y(),
        S[j]);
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
        auto & prof = raw_img.camera_profiles[0];
        cvl::UserCameraProfile user_cam_prof;


        if (raw_img.has_cam_neutral)
        {
            user_cam_prof.xy_white = cvl::cameraNeutralToXy(raw_img.camera_neutral,
                prof.T_ColorMatrices[0],
                prof.T_ColorMatrices[1],
                prof.calibration_temperatures[0],
                prof.calibration_temperatures[1]);

        }
        else
        {
            user_cam_prof.xy_white = Eigen::Vector2f(0.33242f, 0.34743f);
        }
        float exposure = 0.0f;
        float prev_exposure = exposure;
        float shadows = 5.0f;
        float prev_shadows = shadows;
        auto t = std::chrono::steady_clock::now();
        user_cam_prof.updateCameraProfile(prof, *m_ctx, raw_img.stage3_gain,
            raw_img.shadow_scale, user_cam_prof.xy_white,
            exposure, shadows);
        auto t2 = std::chrono::duration<double> (std::chrono::steady_clock::now() - t);
        printf("Update cam profile time %f \n", t2.count());

        float color_temp = user_cam_prof.color_temprature.temperature();
        float color_tint = user_cam_prof.color_temprature.tint();
        float prev_temp = color_temp;
        float prev_color_tint = color_tint;

        std::unique_ptr<napalm::Img> d_raw_img;
        std::unique_ptr<napalm::Buffer> d_lut;
        std::unique_ptr<napalm::Buffer> d_bayer_pattern_matrix;
        std::unique_ptr<napalm::Buffer> d_RGB_cam(
            m_ctx->createBuffer(3 * 3 * sizeof(float),
            napalm::MEM_FLAG_READ_ONLY));
        std::unique_ptr<napalm::Buffer> d_Final_RGB(
            m_ctx->createBuffer(3 * 3 * sizeof(float),
            napalm::MEM_FLAG_READ_ONLY));


        std::unique_ptr<napalm::Img> d_raw_img_linearized;
        std::unique_ptr<napalm::Img> d_rgba_img[3];
        if (!raw_img.linearization_info.linearization_table.empty())
            d_lut.reset(m_ctx->createBuffer(raw_img.linearization_info.linearization_table.size() * 2,
                napalm::MEM_FLAG_READ_ONLY | napalm::MEM_FLAG_USE_HOST_PTR,
                (void*)raw_img.linearization_info.linearization_table.data()));

        d_raw_img.reset(m_ctx->createImg(
            napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R,
                raw_img.mosaic_info.data_format),
            napalm::ImgRegion(raw_img.bounds.w, raw_img.bounds.h), 
            napalm::MEM_FLAG_READ_WRITE));

        d_raw_img_linearized.reset(m_ctx->createImg(
            napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R,
                raw_img.mosaic_info.data_format),
            napalm::ImgRegion(raw_img.linearization_info.active_area.w, 
                raw_img.linearization_info.active_area.h),
            napalm::MEM_FLAG_READ_WRITE | napalm::MEM_FLAG_CREATE_GL_SHARED));

        for (int i = 0; i < 3; ++i)
        {
            d_rgba_img[i].reset(m_ctx->createImg(
                napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA,
                    raw_img.mosaic_info.data_format),
                napalm::ImgRegion(raw_img.linearization_info.active_area.w,
                    raw_img.linearization_info.active_area.h),
                napalm::MEM_FLAG_READ_WRITE | napalm::MEM_FLAG_CREATE_GL_SHARED));
        }


        //upload
        d_raw_img->write(raw_img.img_data, false);

        if (!raw_img.mosaic_info.color_table.empty())
        {
            d_bayer_pattern_matrix.reset(m_ctx->createBuffer(
                raw_img.mosaic_info.color_table.table_data.size(),
                napalm::MEM_FLAG_READ_ONLY | napalm::MEM_FLAG_USE_HOST_PTR,
                (void*)raw_img.mosaic_info.color_table.data()));

        }
        
        //Eigen::Matrix3f T_sRGB_cam = (T_sRGB_XYZ_D50 * T_XYZ_D50_Cam).transpose();
        Eigen::Matrix3f T_RGB_cam = (user_cam_prof.T_RGB_Cam).transpose();
        Eigen::Matrix3f T_FINAL_RGB = (user_cam_prof.T_Final_RGB).transpose();
        d_RGB_cam->write(T_RGB_cam.data(), false);
        d_Final_RGB->write(T_FINAL_RGB.data(), false);
        std::cout << T_RGB_cam << std::endl;



        //linearization (black level and intensity normalization)
        //mapping gl shared objects
        d_raw_img_linearized->mapGLImage();
        for (int i = 0; i < 3; ++i)
            d_rgba_img[i]->mapGLImage();

        cvl::RGBLinearize linearize(*m_ctx);
        cvl::HSVCorrection hsv_correction(*m_ctx);
        cvl::ToneMapping tone_mapping(*m_ctx);

        linearize(
            d_raw_img.get(), 
            d_raw_img_linearized.get(),
            raw_img.linearization_info,
            d_lut.get(),
            d_rgba_img[0].get(),
            raw_img.mosaic_info,
            cvl::DEMOSAIC_METHOD_DFPD,
            d_bayer_pattern_matrix.get(),
            0);
        hsv_correction(d_rgba_img[0].get(),
            d_rgba_img[1].get(),
            d_RGB_cam.get(),
            user_cam_prof.d_hue_sat_map_correction.get(),
            user_cam_prof.white,
            user_cam_prof.black,
            user_cam_prof.black,
            user_cam_prof.d_look_table.get(),
            0);
        tone_mapping(
            d_rgba_img[1].get(),
            d_rgba_img[2].get(),
            user_cam_prof.calc_exposure,
            user_cam_prof.d_tone_mapping_table.get(),
            //user_cam_prof.d_tone_mapping_table->img_size.x,
            d_Final_RGB.get()
        );

      
        //unmapping gl shared resources
        d_raw_img_linearized->unmapGLImage();
        for (int i = 0; i < 3; ++i)
            d_rgba_img[i]->unmapGLImage();
      
        napalm::Img * latest = d_rgba_img[2].get();

        glBindTexture(GL_TEXTURE_2D, d_raw_img_linearized->getGLTextureID());
        GLint swizzleMask[] = { GL_RED, GL_RED, GL_RED, GL_ALPHA };
        glTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_RGBA, swizzleMask);
        glBindTexture(GL_TEXTURE_2D, 0);

        bool se = false;
        bool save_image = false;
        bool tone_changed = false;
        bool ff = true;
        while (m_window->beginRender() && !se)
        {

            ImGui::Begin("stat");
            ImGui::Text("Application average %.3f ms/frame (%.1f FPS)",
                1000.0f / ImGui::GetIO().Framerate, ImGui::GetIO().Framerate);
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
                const float win_rat = latest->img_size.y / float(latest->img_size.x);
                ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, FLT_MAX), [](ImGuiSizeCallbackData * data) {
                    data->DesiredSize = ImVec2(data->DesiredSize.x, data->DesiredSize.x * *(float*)data->UserData);
                }, (void*)&win_rat);
                
                ImGui::Begin("Demosaiced");// , nullptr, ImVec2(400, 400 * win_rat));
                auto w_s = ImGui::GetContentRegionAvail();
                auto tex_id = latest->getGLTextureID();
                ImGui::Image(reinterpret_cast<ImTextureID>(size_t(tex_id)), w_s);
                
                ImGui::End();
            }


            {
                ImGui::Begin("White Balance");
                ImGui::SliderFloat("Color Temperature", &color_temp, 2000.0f, 7500.0f);
                ImGui::SliderFloat("Color tint", &color_tint, -100.0f, 100.0f);
                ImGui::SliderFloat("Exposure", &exposure, -10.0f, 10.0f);
                ImGui::SliderFloat("Shadows", &shadows, -100.0f, 100.0f);
                ImGui::End();
            }

            if (color_temp != prev_temp || color_tint != prev_color_tint ||
                prev_exposure != exposure ||
                prev_shadows != shadows || tone_changed)
            {
                auto t = std::chrono::steady_clock::now();
                user_cam_prof.updateCameraProfile(prof, *m_ctx, raw_img.stage3_gain,
                    raw_img.shadow_scale, cvl::ColorTemperature(color_temp, color_tint),
                    exposure, shadows);
                auto t2 = std::chrono::duration<double>(std::chrono::steady_clock::now() - t);
                printf("Update cam profile time %f \n", t2.count());
                //color_tint = user_cam_prof.color_temprature.tint();
                //Eigen::Matrix3f T_sRGB_cam = (T_sRGB_XYZ_D50 * T_XYZ_D50_Cam).transpose();
                Eigen::Matrix3f T_RGB_cam = (user_cam_prof.T_RGB_Cam).transpose();
                Eigen::Matrix3f T_FINAL_RGB = (user_cam_prof.T_Final_RGB).transpose();
                d_RGB_cam->write(T_RGB_cam.data(), false);
                d_Final_RGB->write(T_FINAL_RGB.data(), false);
                //std::cout << T_RGB_cam << std::endl;

                //linearization (black level and intensity normalization)
                //mapping gl shared objects
                //d_raw_img_linearized->mapGLImage();
                for (int i = 0; i < 3; ++i)
                    d_rgba_img[i]->mapGLImage();
                
                hsv_correction(d_rgba_img[0].get(),
                    d_rgba_img[1].get(),
                    d_RGB_cam.get(),
                    user_cam_prof.d_hue_sat_map_correction.get(),
                    user_cam_prof.white,
                    user_cam_prof.black,
                    user_cam_prof.black,
                    user_cam_prof.d_look_table.get(),
                    0);

                tone_mapping(
                    d_rgba_img[1].get(),
                    d_rgba_img[2].get(),
                    user_cam_prof.calc_exposure,
                    user_cam_prof.d_tone_mapping_table.get(),
                    //user_cam_prof.d_tone_mapping_table->img_size.x,
                    d_Final_RGB.get()
                );

                for (int i = 0; i < 3; ++i)
                    d_rgba_img[i]->unmapGLImage();
                latest = d_rgba_img[2].get();
                prev_temp = color_temp;
                prev_color_tint = color_tint;
                prev_shadows = shadows;
                prev_exposure = exposure;
            }
            
            static std::vector<Eigen::Vector2f> ps = { { 0,0 },{ 1, 1 } };

            tone_changed = false;
            {
                ImGui::Begin("Tone");
                ImVec2 minr = ImGui::GetWindowContentRegionMin();

                {
                    ImVec2 maxr = ImGui::GetWindowContentRegionMax();
                    ImGui::BeginChild("Curv", ImVec2(maxr.x - minr.x, maxr.x - minr.x), true,
                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize
                    );
                    Eigen::Vector2f win_pos = imvec2eigen(ImGui::GetWindowPos());
                    
                    Eigen::Vector2f win_size = imvec2eigen(ImGui::GetWindowSize());
                    
                    static int selected_point_idx = -1;
                    //static bool moving_point_active = false;
                    if (ImGui::IsMouseHoveringWindow() && ImGui::IsMouseClicked(0))
                    {
                        auto mp = ImGui::GetMousePos();
                        auto pos = imvec2eigen(ImVec2((mp.x - win_pos.x()) / win_size.x(), 1.0f - ((mp.y - win_pos.y()) / win_size.y())));

                        int i = 0;
                        for (auto p : ps)
                        {
                            if ((p - pos).norm() < 0.05)
                            {
                                selected_point_idx = i;
                                break;
                            }
                            ++i;
                        }
                        if (selected_point_idx < 0)
                        {
                            ps.push_back(pos);
                            selected_point_idx = int(ps.size() - 1);
                            tone_changed = true;
                        }
                    }
                    if (ImGui::IsMouseHoveringWindow() && ImGui::IsMouseDown(0) && selected_point_idx > 0)
                    {
                        
                        Eigen::Vector2f delta = imvec2eigen(ImGui::GetIO().MouseDelta).cwiseProduct(win_size.cwiseInverse());
                        delta.y() *= -1;
                        ps[selected_point_idx] +=  delta;
                        tone_changed = true;
                    }
                    if (!ImGui::IsMouseDown(0))
                    {
                        
                        auto mp = ImGui::GetMousePos();
                        if (selected_point_idx > 0 && 
                            (mp.x > win_pos.x() + win_size.x() ||
                            mp.y > win_pos.y() + win_size.y() ||
                            mp.x < win_pos.x() || mp.y < win_pos.y()))
                        {
                            //remove selected
                            std::vector<Eigen::Vector2f> tmp(ps.size() - 1);
                            int j = 0;
                            for (int i = 0; i < int(ps.size()); ++i)
                            {
                                if (i != selected_point_idx)
                                {
                                    tmp[j] = ps[i];
                                    ++j;
                                }
                                tone_changed = true;
                            }
                            ps = tmp;
                        }
                        selected_point_idx = -1;
                    }
                    if (ImGui::IsMouseHoveringWindow() && ImGui::IsMouseClicked(1))
                    {
                        auto mp = ImGui::GetMousePos();
                        auto pos = imvec2eigen(ImVec2((mp.x - win_pos.x()) / win_size.x(), 1.0f - ((mp.y - win_pos.y()) / win_size.y())));

                        int i = 0;
                        for (auto p : ps)
                        {
                            if ((p - pos).norm() < 0.05)
                            {
                                //remove selected
                                std::vector<Eigen::Vector2f> tmp(ps.size() - 1);
                                int j = 0;
                                for (int k = 0; k < int(ps.size()); ++k)
                                {
                                    if (k != i)
                                    {
                                        tmp[j] = ps[k];
                                        ++j;
                                    }
                                    tone_changed = true;
                                }
                                ps = tmp;
                                break;
                            }
                            ++i;
                        }
                    }

                    
                    auto dl = ImGui::GetWindowDrawList();
                    for (auto & p : ps)
                    {
                        //std::cout << "pos : " << p.x() << "  " << p.y() << std::endl;
                        dl->AddCircleFilled(eigen2imvec(
                            (Eigen::Vector2f(p.x(), 1- p.y())).cwiseProduct(win_size) + win_pos
                        ), 5, ImColor(255, 255, 255));
                    }
 
                    {
                        static std::vector<ImVec2> im_line(1025);

                        static cvl::TableF tone_table = user_cam_prof.tone_table;
                        if (tone_changed)
                        {
                            auto tmp = ps;
                            std::sort(tmp.begin(), tmp.end(), [](const Eigen::Vector2f & v1, const Eigen::Vector2f & v2) {return v1.x() < v2.x(); });
                            std::vector<float> poly = split_spline(tmp);

                            
                            tone_table.height = 1;
                            tone_table.width = 1025;
                            tone_table.table_data.resize(tone_table.width);
                            for (size_t i = 0; i < 1025; ++i)
                            {
                                float v = i / 1024.0f;
                                tone_table.table_data[i] = eval_spline_segment(poly, tmp, v);

                            }
                            user_cam_prof.updateToneTable(*m_ctx, tone_table);
                        }
                        for (size_t i = 0; i < 1025; ++i)
                        {
                            float v = i / 1025.0f;
                            im_line[i] = eigen2imvec((Eigen::Vector2f(v, 1 - tone_table.table_data[i])).cwiseProduct(win_size) + win_pos);
                        }
                        dl->AddPolyline(im_line.data(), im_line.size(), IM_COL32(255, 0, 0, 255), false, 1);

                    }
                    ImGui::EndChild();
                }
                //ImGui::Text("ASDLMASDASDASDASDAS DAS");
                ImGui::End();
            }


            



            m_window->render();
            if (ImGui::IsKeyPressed(GLFW_KEY_ESCAPE))
                se = true;
            if (ImGui::IsKeyPressed(GLFW_KEY_S))
            {
                {
                    latest->mapGLImage();
                    cv::Mat img(latest->img_size.y, latest->img_size.x, CV_16UC4);
                    latest->read(img.data);
                    cv::Mat img2;
                    img.convertTo(img2, CV_8UC4, 255.0 / 65535.0);
                    cv::cvtColor(img2, img2, CV_RGBA2BGRA);
                    cv::imwrite(raw_img.fname + "processed.png", img2);
                    latest->unmapGLImage();
                }

            }
            else
            {
                save_image = false;
            }
            ff = false;
        }
    }
}



int main(int argc, const char * argv[])
{
    pl::PixelLight pl(argc, argv);
    pl.run();
}



