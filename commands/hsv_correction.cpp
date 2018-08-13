#include "hsv_correction.h"

namespace pl
{
namespace cmd
{

void HSVCorrection::Params::reset()
{
    d_RGB_cam.reset();
    d_T_Sensor_Preview.reset();
    d_hue_sat_map_corr.reset();
    d_look_table2.reset();
}

HSVCorrection::HSVCorrection(Params && p, napalm::Context & ctx) : m_params(std::move(p))
{
    m_hsv_correction.reset(new cvl::HSVCorrection(ctx));
}

HSVCorrection::HSVCorrection(napalm::Context & ctx)
{
    m_hsv_correction.reset(new cvl::HSVCorrection(ctx));
}

HSVCorrection::~HSVCorrection()
{
    m_params.reset();
}

HSVCorrection::Params & HSVCorrection::getParams()
{
    return m_params;
}

void HSVCorrection::execute()
{

    const ImgOperand * input = dynamic_cast<const ImgOperand*>(m_input);
    ImgOperand * output = dynamic_cast<ImgOperand*>(m_output);

    (*m_hsv_correction)(
        input->d_img.get(),
        output->d_img.get(),
        m_params.d_RGB_cam.get(),
        m_params.d_T_Sensor_Preview.get(),
        m_params.d_hue_sat_map_corr.get(),
        m_params.white,
        m_params.black,
        m_params.black,
        m_params.d_look_table2.get(),
        0);
}

void HSVCorrection::undo()
{
}

}
}
