#pragma once
#include <app_utils/command.hpp>
#include <CVLight/hue_sat_map_correction.h>
#include <color/profile.h>
#include "operands.h"

namespace pl
{
namespace cmd
{
class HSVCorrection : public au::Command
{
public:
    struct Params
    {
        std::unique_ptr<napalm::Buffer> d_RGB_cam; /// raw camRGB to RGB 3x3 matrix
        std::unique_ptr<napalm::Buffer> d_T_Sensor_Preview; /// transform preview coordinates to sensor coordinates, 3x3 matrix
        std::unique_ptr<napalm::Img> d_hue_sat_map_corr; /// hue_sat_map correction lookup table
        float white; /// white param
        float black; /// black parm
        float min_black; /// min black
        std::unique_ptr<napalm::Img> d_look_table2; /// look table2
        Eigen::Matrix3f T_RGB_cam;
        void reset();
        void update(
            napalm::Context & ctx, 
            const color::CameraProfile & cam_prof,
            const color::UserCameraProfile & usr_cam_profile);
        void initRawMatrices(napalm::Context & ctx,
                             const Eigen::Matrix3f & T_Sensor_Preview,
                             const color::CameraProfile & cam_prof);
    };
public:
    HSVCorrection(Params && p, napalm::Context & ctx);
    HSVCorrection(const HSVCorrection & o) = delete;
    HSVCorrection & operator =(const HSVCorrection & o) = delete;
    HSVCorrection(napalm::Context & ctx);
    virtual ~HSVCorrection();
    
    Params & getParams();
    virtual void execute();
    virtual void undo();
private:
    std::unique_ptr<cvl::HSVCorrection> m_hsv_correction;
    Params m_params;
};

}
} 