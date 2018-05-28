#pragma once
#include <memory>
#include <napalm/napalm.h>
#include <CVLight/cv_light.h>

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
};
