#pragma once
#include <app_utils/command.hpp>
#include <CVLight/rgb_linearize.h>
#include <color/sensor.h>
#include "operands.h"

namespace pl
{
namespace cmd
{
class Debayer : public au::Command
{
public:
    struct DebayerParams
    {
        color::LinearizationInfo linearize_info;
        std::unique_ptr<napalm::Buffer> d_lut; //optional lookup table
        color::MosaicInfo mosaic_info;
        cvl::DemosaicMethod demosaic_method = cvl::DEMOSAIC_METHOD_DFPD;
        std::unique_ptr<napalm::Buffer> d_bayer_pattern_matrix;

        void init(napalm::Context & ctx,
                  const color::LinearizationInfo & lin_info,
                  const color::MosaicInfo & mos_info);

        void reset();
    };
public:
    Debayer(DebayerParams && p, napalm::Context & ctx);
    Debayer(const Debayer & o) = delete;
    Debayer & operator =(const Debayer & o) = delete;
    Debayer(napalm::Context & ctx);
    virtual ~Debayer();
    void setLinearizedImage(napalm::Img * linearized_img);
    DebayerParams & getParams();
    virtual void execute();
    virtual void undo();
private:
    std::unique_ptr<cvl::RGBLinearize> m_linearize;
    napalm::Img * m_linearized_img = nullptr;
    DebayerParams m_params;
};

}
} 