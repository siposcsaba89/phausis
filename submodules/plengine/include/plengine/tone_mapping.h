#pragma once
#include <app_utils/command.hpp>
#include <CVLight/tone_mapping.h>
#include <color/profile.h>
#include "operands.h"

namespace pl
{
namespace cmd
{
class ToneMapping : public au::Command
{
public:
    struct Params
    {
        float tone_exposure;
        std::unique_ptr<napalm::Img> d_tone_mapping_table;
        color::TableF tone_table;
        std::unique_ptr<napalm::Img> d_look_curve; /// set when the profile has a camera look
        std::unique_ptr<napalm::Buffer> d_look_stage;
        Eigen::Matrix3f T_final_RGB;
        std::unique_ptr<napalm::Buffer> d_Final_RGB; /// from adobe RGB to final RGB color transformation
        void init(const napalm::Context & ctx);
        void reset();
        void update(const napalm::Context & ctx,
                    const color::UserCameraProfile & usr_cam_prof);
        void updateToneMapping(
            const std::vector<Eigen::Vector2f> & curve_control_points,
            napalm::Context & ctx);
    };
public:
    ToneMapping(Params && p, napalm::Context & ctx);
    ToneMapping(const ToneMapping & o) = delete;
    ToneMapping & operator =(const ToneMapping & o) = delete;
    ToneMapping(napalm::Context & ctx);
    virtual ~ToneMapping();
    
    Params & getParams();
    virtual void execute();
    virtual void undo();
private:
    std::unique_ptr<cvl::ToneMapping> m_tone_mapping;
    Params m_params;
};

}
} 