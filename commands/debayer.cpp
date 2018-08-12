#include "debayer.h"
#include "operands.h"

namespace pl
{
namespace cmd
{

Debayer::Debayer()
{
}

Debayer::~Debayer()
{
    m_params.reset();
}

Debayer::Debayer(DebayerParams && p):
    m_params(std::move(p))
{
}

Debayer::DebayerParams & Debayer::getParams()
{
    return m_params;
}

void Debayer::execute()
{
    const ImgOperand * input = dynamic_cast<const ImgOperand*>(m_input);
    ImgOperand * output = dynamic_cast<ImgOperand*>(m_output);
    //m_processing_data.d_raw_img_linearized->mapGLImage();
    //m_processing_data.d_rgba_img_demosaiced->mapGLImage();
    assert(input->d_img != nullptr && output->d_img != nullptr &&
        "Input and output cannot be nullptr!");

    (*m_linearize)(
        input->d_img,
        m_linearized_img,
        m_params.linearize_info,
        m_params.d_lut.get(),
        output->d_img,
        m_params.mosaic_info,
        m_params.demosaic_method,
        m_params.d_bayer_pattern_matrix.get(),
        0);
    //m_processing_data.d_raw_img_linearized->unmapGLImage();
    //m_processing_data.d_rgba_img_demosaiced->unmapGLImage();
}

void Debayer::undo()
{
}

void Debayer::DebayerParams::reset()
{
    d_lut.reset();
    d_bayer_pattern_matrix.reset();
    mosaic_info = cvl::MosaicInfo();
    linearize_info = cvl::LinearizationInfo();
    demosaic_method = cvl::DEMOSAIC_METHOD_DFPD;
}

}
}
