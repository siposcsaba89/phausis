#include "..\include\RawLight\raw_light.h"
#include "dng_color_space.h"
#include "dng_date_time.h"
#include "dng_exceptions.h"
#include "dng_file_stream.h"
#include "dng_globals.h"
#include "dng_host.h"
#include "dng_ifd.h"
#include "dng_image_writer.h"
#include "dng_info.h"
#include "dng_linearization_info.h"
#include "dng_mosaic_info.h"
#include "dng_negative.h"
#include "dng_preview.h"
#include "dng_render.h"
#include "dng_simple_image.h"
#include "dng_tag_codes.h"
#include "dng_tag_types.h"
#include "dng_tag_values.h"
#include "dng_xmp.h"
#include "dng_xmp_sdk.h"
#include "dng_camera_profile.h"

#include <opencv2/opencv.hpp>

extern int main2(int argc, const char **argv);

namespace rl
{
RawFileLoader::RawFileLoader()
{

    //std::vector<const char *> args
    //{
    //    "dcraw.exe",
    //    "-v",
    //    "-i",
    //    raw_file.c_str()
    //};
    //
    //main2(int(args.size()), args.data());
}



double GammaCompress_sRGB(double linear)
{
    return   (linear <= 0.0031308)
        ? (12.92 * linear)
        : (1.055 * pow(linear, 1.0 / 1.7) - 0.055);
}

void RawFileLoader::open(const std::string & raw_file, napalm::Context * ctx)
{

    dng_xmp_sdk::InitializeSDK();

    dng_file_stream stream(raw_file.c_str());

    dng_host host;

    uint32 gPreferredSize = 0;
    uint32 gMinimumSize = 0;
    uint32 gMaximumSize = 0;

    host.SetPreferredSize(gPreferredSize);
    host.SetMinimumSize(gMinimumSize);
    host.SetMaximumSize(gMaximumSize);


    host.ValidateSizes();

    dng_string gDumpStage1;
    dng_string gDumpStage2;
    dng_string gDumpStage3;
    dng_string gDumpTIF;
    dng_string gDumpDNG;

    if (host.MinimumSize())
    {

        host.SetForPreview(true);

        gDumpDNG.Clear();

    }

    if (gDumpDNG.NotEmpty())
    {

        host.SetSaveDNGVersion(dngVersion_SaveDefault);

        host.SetSaveLinearDNG(false);

        host.SetKeepOriginalFile(false);

    }
    {

        dng_info info;

        info.Parse(host, stream);

        info.PostParse(host);

        if (!info.IsValidDNG())
        {
            m_status = STATUS_BAD_FORMAT;
        }

        m_dng_negative.reset(host.Make_dng_negative());

        //parse dng raw file
        m_dng_negative->Parse(host, stream, info);
        m_dng_negative->PostParse(host, stream, info);

        {
            dng_timer timer("Raw image read time");
            m_dng_negative->ReadStage1Image(host, stream, info);
        }
        if (info.fMaskIndex != -1)
        {
            dng_timer timer("Transparency mask read time");
            m_dng_negative->ReadTransparencyMask(host, stream, info);
        }

        m_dng_negative->ValidateRawImageDigest(host);

        // Metadata.
        m_dng_negative->SynchronizeMetadata();
        const dng_image * raw_img = m_dng_negative->Stage1Image();

        
#if 0
        //Build the stage 2 (linearized and range mapped) image.
        //black level substraction
        {
            dng_timer timer("Linearization time");
            m_dng_negative->BuildStage2Image(host);
        }
        m_dng_negative->BuildStage3Image(host, -1);
        const dng_image * raw_img_rgb = m_dng_negative->Stage3Image();
        
        dng_const_tile_buffer dng_buffer_rgb(*raw_img_rgb, raw_img_rgb->Bounds());
        
        
        cv::Mat img_rgb(dng_buffer_rgb.Area().b, dng_buffer_rgb.Area().r, CV_16UC3);
        
        for (size_t j = 0; j < img_rgb.rows; ++j)
        {
            for (size_t i = 0; i < img_rgb.cols; ++i)
            {
                auto & color = img_rgb.at<cv::Vec3w>(j, i);
                color[2] = *dng_buffer_rgb.ConstPixel_uint16(j, i, 0);
                color[1] = *dng_buffer_rgb.ConstPixel_uint16(j, i, 1);
                color[0] = *dng_buffer_rgb.ConstPixel_uint16(j, i, 2);
            }
        }
        imwrite("d:/test_dng_interpolate_fuji.png", img_rgb);
#elif 0
        {
            dng_timer timer("Linearization time");
            m_dng_negative->BuildStage2Image(host);
        }
        dng_const_tile_buffer dng_buffer_lin(*m_dng_negative->Stage2Image(), m_dng_negative->Stage2Image()->Bounds());
        
        cv::Mat img(dng_buffer_lin.Area().b, dng_buffer_lin.Area().r, CV_16UC1, 
            (char*)dng_buffer_lin.ConstPixel_uint16(0, 0, 0)),img_rgb;
        cv::cvtColor(img, img_rgb, CV_BayerBG2BGR);
        imwrite("d:/test_cv_demosaic_nikon.png", img_rgb);
#if APPLY_CC
        cv::Mat color_mat_cv(3, 3, CV_64FC1);
        color_mat_cv.at<double>(0) = color_mat[0][0];
        color_mat_cv.at<double>(1) = color_mat[0][1];
        color_mat_cv.at<double>(2) = color_mat[0][2];
        color_mat_cv.at<double>(3) = color_mat[1][0];
        color_mat_cv.at<double>(4) = color_mat[1][1];
        color_mat_cv.at<double>(5) = color_mat[1][2];
        color_mat_cv.at<double>(6) = color_mat[2][0];
        color_mat_cv.at<double>(7) = color_mat[2][1];
        color_mat_cv.at<double>(8) = color_mat[2][2];

        cv::Mat color_rgb_xyz(3, 3, CV_64FC1);

        color_rgb_xyz.at<double>(0) = 2.0413690;
        color_rgb_xyz.at<double>(1) = -0.5649464;
        color_rgb_xyz.at<double>(2) = -0.3446944;
        color_rgb_xyz.at<double>(3) = -0.9692660;
        color_rgb_xyz.at<double>(4) = 1.8760108;
        color_rgb_xyz.at<double>(5) = 0.0415560;
        color_rgb_xyz.at<double>(6) = 0.0134474;
        color_rgb_xyz.at<double>(7) = -0.1183897;
        color_rgb_xyz.at<double>(8) = 1.0154096;

        //color_mat_cv = color_mat_cv.inv();
        color_mat_cv = color_rgb_xyz * color_mat_cv.inv();
        //std::cout << color_mat_cv << std::endl;
        double scale = 2.4f;

        //color_mat_cv = color_rgb_xyz * cv::Mat::eye(3, 3, CV_64FC1);
        cv::imwrite("d:/raw_rgb.png", img_rgb);
        for (size_t j = 0; j < img_rgb.rows; ++j)
        {
            for (size_t i = 0; i < img_rgb.cols; ++i)
            {
                auto color = img_rgb.at<cv::Vec3w>(j, i);

                float r = color[2];
                float g = color[1];
                float b = color[0];



                double r2 = scale * (color_mat_cv.at<double>(0) * r + color_mat_cv.at<double>(1) * g + color_mat_cv.at<double>(2) * b);
                double g2 = scale * (color_mat_cv.at<double>(3) * r + color_mat_cv.at<double>(4) * g + color_mat_cv.at<double>(5) * b);
                double b2 = scale * (color_mat_cv.at<double>(6) * r + color_mat_cv.at<double>(7) * g + color_mat_cv.at<double>(8) * b);

                r2 = GammaCompress_sRGB(r2 / 65535.0) * 65535.0;
                g2 = GammaCompress_sRGB(g2 / 65535.0) * 65535.0;
                b2 = GammaCompress_sRGB(b2 / 65535.0) * 65535.0;

                img_rgb.at<cv::Vec3w>(j, i) = cv::Vec3w(
                    ushort(std::min(std::max(b2, 0.0), 65535.0)),
                    ushort(std::min(std::max(g2, 0.0), 65535.0)),
                    ushort(std::min(std::max(r2, 0.0), 65535.0))
                );

            }
        }
        cv::imwrite("d:/raw_rgb_cc.png", img_rgb);
        cv::Mat img2;
        cv::resize(img_rgb, img2, cv::Size(img_rgb.cols / 4, img_rgb.rows / 4));

        //img.convertTo(img2, CV_8UC1, 1.0f / 65536.0f);
        cv::imshow("alma", img2);
        cv::waitKey(0);
        int k = 0;
#endif

#endif
        auto * mi = m_dng_negative->GetMosaicInfo();
        dng_const_tile_buffer dng_buffer(*raw_img, raw_img->Bounds());
        if (dng_buffer.fPixelType == ttShort)
        {
            m_raw_image.img_data = (const uint8_t*)dng_buffer.ConstPixel_uint16(0, 0);
            m_raw_image.mosaic_info.data_format = cvl::MosaicInfo::DATA_FORMAT_UINT16;
        }
        else if (dng_buffer.fPixelType == ttByte)
        {
            m_raw_image.img_data = (const uint8_t*)dng_buffer.ConstPixel_uint8(0, 0);
            m_raw_image.mosaic_info.data_format = cvl::MosaicInfo::DATA_FORMAT_UINT8;
        }
        m_raw_image.bounds = cvl::Rect2i(dng_buffer.Area().l, dng_buffer.Area().t,
            dng_buffer.Area().r, dng_buffer.Area().b);
        for (uint32_t i = 0; i < m_dng_negative->ProfileCount(); ++i)
        {
            auto & dng_prof = m_dng_negative->ProfileByIndex(i);
            CameraProfile prof;
            for (int cm = 0; cm < 2; ++cm)
            {
                bool has_mat = (cm == 0 ? dng_prof.HasColorMatrix1() :
                    dng_prof.HasColorMatrix2());
                if (has_mat)
                {
                    //reading color matrices
                    {
                        dng_matrix color_mat =
                            (cm == 0 ? dng_prof.ColorMatrix1() :
                                dng_prof.ColorMatrix2());
                        
                        if (!color_mat.IsEmpty())
                        {
                            dng_prof.NormalizeColorMatrix(color_mat);
            
                            Eigen::Matrix3f color_matrix;
                            for (int j = 0; j < 3; ++j)
                            {
                                for (int k = 0; k < 3; ++k)
                                {
                                    color_matrix(j, k) = float(color_mat[j][k]);
                                }
                            }
                            prof.T_CM.emplace_back(color_matrix);
                        }
                    }
                    //reading Reduction matrices
                    {
                        dng_matrix red_mat =
                            (cm == 0 ? dng_prof.ReductionMatrix1() :
                                dng_prof.ReductionMatrix2());
                        if (!red_mat.IsEmpty())
                        {
                            Eigen::Matrix3f matrix;
                            for (int j = 0; j < 3; ++j)
                            {
                                for (int k = 0; k < 3; ++k)
                                {
                                    matrix(j, k) = float(red_mat[j][k]);
                                }
                            }
                            prof.T_RM.emplace_back(matrix);
                        }
                    }
                    //reading forward matrices
                    {
                        dng_matrix dng_mat =
                            (cm == 0 ? dng_prof.ForwardMatrix1() :
                                dng_prof.ForwardMatrix2());
                        if (!dng_mat.IsEmpty())
                        {
                            dng_prof.NormalizeForwardMatrix(dng_mat);
                            Eigen::Matrix3f matrix;
                            for (int j = 0; j < 3; ++j)
                            {
                                for (int k = 0; k < 3; ++k)
                                {
                                    matrix(j, k) = float(dng_mat[j][k]);
                                }
                            }
                            prof.T_FM.emplace_back(matrix);
                        }
                    }
                    //reading calibration matrices matrices
                    {
                        Eigen::Matrix3f matrix = Eigen::Matrix3f::Identity();
                        if (m_dng_negative->CameraCalibrationSignature() ==
                            dng_prof.ProfileCalibrationSignature())
                        {
                            dng_matrix dng_mat =
                                (cm == 0 ? m_dng_negative->CameraCalibration1() :
                                    m_dng_negative->CameraCalibration2());
                            if (!dng_mat.IsEmpty())
                            {
                                for (int j = 0; j < 3; ++j)
                                {
                                    for (int k = 0; k < 3; ++k)
                                    {
                                        matrix(j, k) = float(dng_mat[j][k]);
                                    }
                                }
                                prof.T_CC.emplace_back(matrix);
                            }
                        }
                    }
                }
                dng_prof.CalibrationTemperature1();
                if (cm == 0)
                    prof.calibration_temperatures.push_back(
                        illuminantToTemperature(dng_prof.CalibrationIlluminant1()));
                else
                    prof.calibration_temperatures.push_back(
                        illuminantToTemperature(dng_prof.CalibrationIlluminant2()));
            
            }
            prof.T_AB = Eigen::Vector3f(
                (float)m_dng_negative->AnalogBalance(0),
                (float)m_dng_negative->AnalogBalance(1),
                (float)m_dng_negative->AnalogBalance(2)).asDiagonal();
            
            prof.T_CM[0] = prof.T_AB * prof.T_CC[0] * prof.T_CM[0];
            
            if (prof.T_CM.size() == 1 || prof.calibration_temperatures[0] <= 0.0f)
            {
                prof.calibration_temperatures.resize(2, 5000.0f);
                prof.calibration_temperatures[0] = 5000.0f;
                prof.calibration_temperatures[1] = 5000.0f;
                prof.T_CM.resize(2);
                prof.T_CM[1] = prof.T_CM[0]; // color matrix
                if (!prof.T_FM.empty())
                {
                    prof.T_FM.resize(2);
                    prof.T_FM[1] = prof.T_FM[0]; // forward matrix
                }
                prof.T_RM.resize(2);
                prof.T_RM[1] = prof.T_RM[0]; // reduction matrix
                prof.T_CC.resize(2);
                prof.T_CC[1] = prof.T_CC[0]; // calibration matrix
            }
            else
            {
                prof.T_CM[1] = prof.T_AB * prof.T_CC[1] * prof.T_CM[1];
            
                if (prof.calibration_temperatures[0] > prof.calibration_temperatures[1])
                {
                    std::swap(prof.calibration_temperatures[0], prof.calibration_temperatures[1]);
                    std::swap(prof.T_CM[0], prof.T_CM[1]);
                    if (!prof.T_FM.empty())
                        std::swap(prof.T_FM[0], prof.T_FM[1]);
                    std::swap(prof.T_RM[0], prof.T_RM[1]);
                    std::swap(prof.T_CC[0], prof.T_CC[1]);
                }
            
            }
            
            
            if (m_dng_negative->HasCameraNeutral())
            {
                auto dng_cam_n = m_dng_negative->CameraNeutral();
                Eigen::Vector3f cam_neutral(
                    (float)dng_cam_n[0],
                    (float)dng_cam_n[1],
                    (float)dng_cam_n[2]
                );
            
                prof.default_xy_white_point = cvl::CameraNeutralToCIExyWB(cam_neutral,
                    prof.T_CM[0], prof.T_CM[1], 
                    prof.calibration_temperatures[0],
                    prof.calibration_temperatures[1]);
            
            }
            else
            {
                prof.default_xy_white_point = Eigen::Vector2f(0.33242f, 0.34743f);
            }
            
            
            float color_temp = cvl::CIExyToCCT(prof.default_xy_white_point);
            float alpha;
            cvl::findInterpolationCoefficients(prof.calibration_temperatures[0], 
                prof.calibration_temperatures[1], color_temp, alpha);
            
            prof.T_CM_I = alpha * prof.T_CM[0] + (1 - alpha)* prof.T_CM[1];
            if (!prof.T_FM.empty())
                prof.T_FM_I = alpha * prof.T_FM[0] + (1 - alpha)* prof.T_FM[1];
            if (!prof.T_RM.empty())
                prof.T_RM_I = alpha * prof.T_RM[0] + (1 - alpha)* prof.T_RM[1];
            prof.T_CC_I = alpha * prof.T_CC[0] + (1 - alpha)* prof.T_CC[1];
            
            prof.cameraWhite = prof.T_CM_I * cvl::xy2XYZ(prof.default_xy_white_point);
            
            float white_scale = 1.0f / prof.cameraWhite.maxCoeff();
            prof.cameraWhite(0) = cvl::clamp(white_scale * prof.cameraWhite(0), 0.0001f, 1.0f);
            prof.cameraWhite(1) = cvl::clamp(white_scale * prof.cameraWhite(1), 0.0001f, 1.0f);
            prof.cameraWhite(2) = cvl::clamp(white_scale * prof.cameraWhite(2), 0.0001f, 1.0f);
            //0.3457, 0.3585 D50 coord
            Eigen::Matrix3f T_D50_PCS = cvl::BradfordCromaticAdaptationMatrix(
                cvl::xy2XYZ(cvl::D50_white_xy),
                cvl::xy2XYZ(prof.default_xy_white_point)
            );
            prof.T_Cam_PCS = prof.T_CM_I * T_D50_PCS;
            
            float s = 1.0f / (prof.T_Cam_PCS * cvl::xy2XYZ(cvl::D50_white_xy)).maxCoeff();
            prof.T_Cam_PCS = s * prof.T_Cam_PCS;
            
            if (!prof.T_FM.empty())
            {
                Eigen::Matrix3f individual_ref = (prof.T_AB * prof.T_CC_I).inverse();
                Eigen::Vector3f ref_cam_white = individual_ref * prof.cameraWhite;
                prof.T_PCS_Cam = prof.T_FM_I * ref_cam_white.asDiagonal().inverse() * individual_ref;
            }
            else
            {
                prof.T_PCS_Cam = prof.T_Cam_PCS.inverse();
            }
            
            
            ///pro photo pcs matrix
            Eigen::Matrix3f pcs;
            pcs <<
                0.7977f, 0.1352f, 0.0313f,
                0.2880f, 0.7119f, 0.0001f,
                0.0000f, 0.0000f, 0.8249f;
            Eigen::Matrix3f  T_matrix_formPCS =  cvl::createPCSMatrix(pcs);
            prof.T_RGB_Cam = T_matrix_formPCS * prof.T_PCS_Cam;
            
            
            CameraProfile::HueSatMap & hsm = prof.hue_sat_map_I;
            auto map1 = dng_prof.HueSatDeltas1();
            auto map2 = dng_prof.HueSatDeltas2();
            
            // Must have the same dimensions.
            uint32_t map1_HueDivisions;
            uint32_t map1_SatDivisions;
            uint32_t map1_ValDivisions;
            uint32_t map2_HueDivisions;
            uint32_t map2_SatDivisions;
            uint32_t map2_ValDivisions;
            
            
            if (alpha >= 1.0)
            {
                if (!map1.IsValid())
                {
                    assert("map1 is not valid");
                    std::runtime_error("map1 is not valid");
                }
                map1.GetDivisions(map1_HueDivisions, map1_SatDivisions,
                    map1_ValDivisions);
                hsm.hue_divisions = map1_HueDivisions;
                hsm.sat_divisions = map1_SatDivisions;
                hsm.val_divisions = map1_ValDivisions;
                hsm.hue_step = map1_SatDivisions;
                hsm.val_step = hsm.hue_step * hsm.hue_divisions;
                uint32_t size = hsm.val_divisions * hsm.hue_divisions * hsm.sat_divisions;
                hsm.deltas.resize(size);
            
                const dng_hue_sat_map::HSBModify *data1 = map1.GetConstDeltas();
            
                uint32 count = map1.DeltasCount();
            
                for (uint32 index = 0; index < count; index++)
                {
            
                    hsm.deltas[index].hue_shift = data1->fHueShift;
            
                    hsm.deltas[index].sat_scale = data1->fSatScale;
            
                    hsm.deltas[index].val_scale = data1->fValScale;
            
                    data1++;
                }
            
            }
            
            else if (alpha <= 0.0)
            {
                if (!map2.IsValid())
                {
                    assert("map2 is not valid");
                    std::runtime_error("map2 is not valid");
                }
                map2.GetDivisions(map2_HueDivisions, map2_SatDivisions,
                    map2_ValDivisions);
            
                hsm.hue_divisions = map1_HueDivisions;
                hsm.sat_divisions = map1_SatDivisions;
                hsm.val_divisions = map1_ValDivisions;
                hsm.hue_step = map1_SatDivisions;
                hsm.val_step = hsm.hue_step * hsm.hue_divisions;
                uint32_t size = hsm.val_divisions * hsm.hue_divisions * hsm.sat_divisions;
                hsm.deltas.resize(size);
                const dng_hue_sat_map::HSBModify *data1 = map2.GetConstDeltas();
            
                uint32 count = map2.DeltasCount();
            
                for (uint32 index = 0; index < count; index++)
                {
            
                    hsm.deltas[index].hue_shift = data1->fHueShift;
            
                    hsm.deltas[index].sat_scale = data1->fSatScale;
            
                    hsm.deltas[index].val_scale = data1->fValScale;
            
                    data1++;
                }
            
            }
            
            else // Both maps must be valid if we are using both.
            {
                if(!map1.IsValid() || !map2.IsValid())
                {
                    assert("map1 or map2 is not valid");
                    std::runtime_error("map1 or map2 is not valid");
                }
                map1.GetDivisions(map1_HueDivisions, map1_SatDivisions,
                    map1_ValDivisions);
                map2.GetDivisions(map2_HueDivisions, map2_SatDivisions,
                    map2_ValDivisions);
            
                if (map1_HueDivisions != map2_HueDivisions ||
                    map1_SatDivisions != map2_SatDivisions ||
                    map1_ValDivisions != map2_ValDivisions)
                {
            
                    assert("map1 and map2 have different sizes");
                    std::runtime_error("map1 and map2 have different sizes");
            
                }
            
                // Make table to hold interpolated results.
            
                //AutoPtr<dng_hue_sat_map> result(new dng_hue_sat_map);
            
                
                hsm.hue_divisions = map1_HueDivisions;
                hsm.sat_divisions = map1_SatDivisions;
                hsm.val_divisions = map1_ValDivisions;
                hsm.hue_step = map1_SatDivisions;
                hsm.val_step = hsm.hue_step * hsm.hue_divisions;
                uint32_t size = hsm.val_divisions * hsm.hue_divisions * hsm.sat_divisions;
                hsm.deltas.resize(size);
                // Interpolate between the tables.
            
                float w1 = (float)alpha;
                float w2 = 1.0f - w1;
            
                const dng_hue_sat_map::HSBModify *data1 = map1.GetConstDeltas();
                const dng_hue_sat_map::HSBModify *data2 = map2.GetConstDeltas();
            
                //sHSBModify *data3 = result->SafeGetDeltas();
            
                uint32 count = map1.DeltasCount();
            
                for (uint32 index = 0; index < count; index++)
                {
            
                    hsm.deltas[index].hue_shift = w1 * data1->fHueShift +
                        w2 * data2->fHueShift;
            
                    hsm.deltas[index].sat_scale = w1 * data1->fSatScale +
                        w2 * data2->fSatScale;
            
                    hsm.deltas[index].val_scale = w1 * data1->fValScale +
                        w2 * data2->fValScale;
            
                    data1++;
                    data2++;
                }

                
                prof.d_hue_sat_map_correction = ctx->createImg(
                    napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_FLOAT),
                    napalm::ImgRegion(hsm.sat_divisions, hsm.hue_divisions, hsm.val_divisions));
                prof.d_hue_sat_map_correction->write(hsm.deltas.data());
            
            }
            
            auto & lt = prof.look_table;
            if (dng_prof.HasLookTable())
            {
                lt.reset(new CameraProfile::HueSatMap());
            
                if (!dng_prof.LookTable().IsValid())
                { 
                    assert("map1 is not valid");
                    std::runtime_error("map1 is not valid");
                }
                dng_prof.LookTable().GetDivisions(map1_HueDivisions, map1_SatDivisions,
                    map1_ValDivisions);
                lt->hue_divisions = map1_HueDivisions;
                lt->sat_divisions = map1_SatDivisions;
                lt->val_divisions = map1_ValDivisions;
                lt->hue_step = map1_SatDivisions;
                lt->val_step = lt->hue_step * lt->hue_divisions;
                uint32_t size = lt->val_divisions * lt->hue_divisions * lt->sat_divisions;
                lt->deltas.resize(size);
            
                const dng_hue_sat_map::HSBModify *data1 = dng_prof.LookTable().GetConstDeltas();
            
                uint32 count = dng_prof.LookTable().DeltasCount();
            
                for (uint32 index = 0; index < count; index++)
                {
            
                    lt->deltas[index].hue_shift = data1->fHueShift;
            
                    lt->deltas[index].sat_scale = data1->fSatScale;
            
                    lt->deltas[index].val_scale = data1->fValScale;
            
                    data1++;
                }

                prof.d_look_table = ctx->createImg(
                    napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_FLOAT),
                    napalm::ImgRegion(lt->sat_divisions, lt->hue_divisions, lt->val_divisions));
                prof.d_look_table->write(lt->deltas.data());

            }
            
            if (dng_prof.HueSatMapEncoding() != encoding_Linear)
            {
                assert("linearize needed!");
                std::runtime_error("linearute HSV table");
                //TODO
            }
            if (dng_prof.LookTableEncoding() != encoding_Linear)
            {
                assert("linearize needed!");
                std::runtime_error("linearize lokk table");
                //TODO
            }
            
            
            ///exposure curv
            prof.exposure = 0.0f;
            prof.total_baseline_exposure = m_dng_negative->TotalBaselineExposure(
                dng_prof.ProfileID()
            );
            prof.stage3_gain = m_dng_negative->Stage3Gain();
            prof.shadows = 5.0f; // default value
            prof.shadow_scale = m_dng_negative->ShadowScale();

            prof.calc_exposure = prof.exposure + prof.total_baseline_exposure -
                (std::log(prof.stage3_gain) / std::log(2.0f));
            prof.white = 1.0f / std::pow(2.0f, std::max(0.0f, prof.calc_exposure));

            prof.black = prof.shadows * prof.shadow_scale * prof.stage3_gain * 0.001f;
            prof.black = std::min(prof.black, 0.99f * prof.white);

            //tonecurv
            prof.tone_mapping_table_size = int(sizeof(cvl::default_tone_curv_table) / sizeof(float));
            prof.d_tone_mapping_table = ctx->createImg(
                napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_INTENSITY, napalm::DATA_TYPE_FLOAT),
                napalm::ImgRegion(prof.tone_mapping_table_size));

            std::vector<float> tmp(prof.tone_mapping_table_size);
            memcpy(tmp.data(), cvl::default_tone_curv_table, prof.tone_mapping_table_size * sizeof(float));
            prof.d_tone_mapping_table->write(tmp.data());

            //final srgb machint
            Eigen::Matrix3f T_sRGB_PCS;
            T_sRGB_PCS <<
                0.4361f, 0.3851f, 0.1431f, // srgb matrix
                0.2225f, 0.7169f, 0.0606f,
                0.0139f, 0.0971f, 0.7141f;
            T_sRGB_PCS = cvl::createPCSMatrix(T_sRGB_PCS);
            prof.T_Final_RGB = T_sRGB_PCS * T_matrix_formPCS.inverse();

            ///GAMMA
            //if (x <= 0.0031308)
            //    return x * 12.92;
            //
            //else
            //    return 1.055 * pow(x, 1.0 / 2.4) - 0.055;

            ///INVERSE
            //if (y <= 0.0031308 * 12.92)
            //    return y * (1.0 / 12.92);
            //
            //else
            //    return pow((y + 0.055) * (1.0 / 1.055), 2.4);
            m_raw_image.camera_profiles.emplace_back(prof);

        }

      
       


        auto & mmi = m_raw_image.mosaic_info;
        if (mi->fCFAPatternSize.v > 2 || mi->fCFAPatternSize.h > 2)
        {
            mmi.pattern_size_x = mi->fCFAPatternSize.h;
            mmi.pattern_size_y = mi->fCFAPatternSize.v;
            mmi.color_table.resize(mmi.pattern_size_x * mmi.pattern_size_y);

            for (int32_t j = 0; j < mmi.pattern_size_y; ++j)
            { 
                for (int32_t i = 0; i < mmi.pattern_size_x; ++i)
                {
                    mmi.color_table[j * mmi.pattern_size_x + i] = mi->fCFAPattern[j][i];
                }
            }
            mmi.pattern = cvl::MosaicInfo::PATTERN_RGGB;
        }
        else if (mi->fCFAPatternSize.v == 2 || mi->fCFAPatternSize.h == 2)
        {
            if (mi->fCFAPattern[0][0] == 0 && mi->fCFAPattern[0][1] == 1 &&
                mi->fCFAPattern[1][0] == 1 && mi->fCFAPattern[1][1] == 2)
            {
                m_raw_image.mosaic_info.pattern = cvl::MosaicInfo::PATTERN_RGGB;
            }
            else if (mi->fCFAPattern[0][0] == 2 && mi->fCFAPattern[0][1] == 1 &&
                mi->fCFAPattern[1][0] == 1 && mi->fCFAPattern[1][1] == 0)
            {
                m_raw_image.mosaic_info.pattern = cvl::MosaicInfo::PATTERN_BGGR;
            }
            else if (mi->fCFAPattern[0][0] == 1 && mi->fCFAPattern[0][1] == 0 &&
                mi->fCFAPattern[1][0] == 2 && mi->fCFAPattern[1][1] == 1)
            {
                m_raw_image.mosaic_info.pattern = cvl::MosaicInfo::PATTERN_GRBG;
            }
            else if (mi->fCFAPattern[0][0] == 1 && mi->fCFAPattern[0][1] == 2 &&
                mi->fCFAPattern[1][0] == 0 && mi->fCFAPattern[1][1] == 1)
            {
                m_raw_image.mosaic_info.pattern = cvl::MosaicInfo::PATTERN_GBRG;
            }
            else
            {
                assert(false && "unknown bayer pattern!");
            }
        }
        else
        {
            assert(false && "Wrong bayer pattern size!");
        }

        const auto * li = m_dng_negative->GetLinearizationInfo();
        if (li->fBlackDeltaH.Get())
            m_raw_image.linearization_info.black_delta_h = 
            float(li->fBlackDeltaH.Get()->Buffer_real64()[0]);
        if (li->fBlackDeltaV.Get())
            m_raw_image.linearization_info.black_delta_v =
            float(li->fBlackDeltaV.Get()->Buffer_real64()[0]);

        m_raw_image.linearization_info.black_level =
            float(li->fBlackLevel[0][0][0]);
        m_raw_image.linearization_info.white_level =
            float(li->fWhiteLevel[0]);
        m_raw_image.linearization_info.active_area = cvl::Rect2i(
            li->fActiveArea.l,
            li->fActiveArea.t,
            li->fActiveArea.r - li->fActiveArea.l,
            li->fActiveArea.b - li->fActiveArea.t);

        auto & lt = m_raw_image.linearization_info.linearization_table;
        if (li->fLinearizationTable.Get())
        {
            lt.resize(li->fLinearizationTable.Get()->LogicalSize() / 2);
            memcpy(lt.data(), li->fLinearizationTable.Get()->Buffer_uint16(), lt.size() * 2);
        }

        m_raw_image.exif_info.camera_name = m_dng_negative->GetExif()->fModel.Get();
        m_raw_image.exif_info.lens_name = m_dng_negative->GetExif()->fLensName.Get();
        //m_dng_negative->GetExif()->fFocalLength
    }

    dng_xmp_sdk::TerminateSDK();



    //m_raw_file.open(raw_file, std::ios::binary);
    //
    //if (!m_raw_file.is_open())
    //{
    //    m_status = STATUS_FAILED_TO_OPEN;
    //    return;
    //
    //}
    //
    //ByteOrder byte_order = BYTE_ORDER_BIG_ENDIAN;
    //m_raw_file.read((char*)&byte_order, sizeof(byte_order));
    //if (byte_order != BYTE_ORDER_LITTLE_ENDIAN)
    //    byte_order = BYTE_ORDER_BIG_ENDIAN;
    //int32_t hlen;
    //m_raw_file.read((char*)&hlen, sizeof(hlen));
    //hlen = _byteswap_ulong(hlen);

}
void RawFileLoader::close()
{
}
void RawFileLoader::readExif(ExifInfo & exif_info)
{
}
void RawFileLoader::readRaw(char * data)
{
}
void RawFileLoader::readJpeg(char * data)
{
}
void RawFileLoader::readRaw(std::vector<uint8_t>& data)
{
}
void RawFileLoader::readJpeg(std::vector<uint8_t>& data)
{
}
const RawImage & RawFileLoader::getRawImage() const
{
    return m_raw_image;
}
RawFileLoader::~RawFileLoader()
{
    m_dng_negative.reset();
    m_raw_image.img_data = nullptr;
}


float illuminantToTemperature(uint32_t illuminant)
{
    switch (illuminant)
    {

    case LIGHT_SOURCE_StandardLightA:
    case LIGHT_SOURCE_Tungsten:
    {
        return 2850.0;
    }

    case LIGHT_SOURCE_ISOStudioTungsten:
    {
        return 3200.0;
    }

    case LIGHT_SOURCE_D50:
    {
        return 5000.0;
    }

    case LIGHT_SOURCE_D55:
    case LIGHT_SOURCE_Daylight:
    case LIGHT_SOURCE_FineWeather:
    case LIGHT_SOURCE_Flash:
    case LIGHT_SOURCE_StandardLightB:
    {
        return 5500.0;
    }

    case LIGHT_SOURCE_D65:
    case LIGHT_SOURCE_StandardLightC:
    case LIGHT_SOURCE_CloudyWeather:
    {
        return 6500.0;
    }

    case LIGHT_SOURCE_D75:
    case LIGHT_SOURCE_Shade:
    {
        return 7500.0;
    }

    case LIGHT_SOURCE_DaylightFluorescent:
    {
        return (5700.0 + 7100.0) * 0.5;
    }

    case LIGHT_SOURCE_DayWhiteFluorescent:
    {
        return (4600.0 + 5500.0) * 0.5;
    }

    case LIGHT_SOURCE_CoolWhiteFluorescent:
    case LIGHT_SOURCE_Fluorescent:
    {
        return (3800.0 + 4500.0) * 0.5;
    }

    case LIGHT_SOURCE_WhiteFluorescent:
    {
        return (3250.0 + 3800.0) * 0.5;
    }

    case LIGHT_SOURCE_WarmWhiteFluorescent:
    {
        return (2600.0 + 3250.0) * 0.5;
    }

    default:
    {
        return 0.0;
    }

    }

}

}
