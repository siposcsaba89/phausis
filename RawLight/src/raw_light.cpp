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
RawFileLoader::RawFileLoader(const std::string & raw_file)
{
    open(raw_file);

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

void RawFileLoader::open(const std::string & raw_file)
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
                    prof.calibration_illuminant.push_back(dng_prof.CalibrationIlluminant1());
                else
                    prof.calibration_illuminant.push_back(dng_prof.CalibrationIlluminant2());

            }
            prof.T_AB = Eigen::Vector3f(
                (float)m_dng_negative->AnalogBalance(0),
                (float)m_dng_negative->AnalogBalance(1),
                (float)m_dng_negative->AnalogBalance(2)).asDiagonal();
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
