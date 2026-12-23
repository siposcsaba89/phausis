#include <plengine/debayer.h>
#include <cassert>
#include <plengine/operands.h>

namespace pl
{
namespace cmd
{

Debayer::Debayer(napalm::Context & ctx)
{
    m_linearize.reset(new cvl::RGBLinearize(ctx));
}

Debayer::~Debayer()
{
    m_params.reset();
}

void Debayer::setLinearizedImage(napalm::Img * linearized_img)
{
    m_linearized_img = linearized_img;
}

Debayer::Debayer(DebayerParams && p, napalm::Context & ctx):
    m_params(std::move(p))
{
    m_linearize.reset(new cvl::RGBLinearize(ctx));
}

Debayer::DebayerParams & Debayer::getParams()
{
    return m_params;
}

void Debayer::execute()
{
    const ImgOperand * input = dynamic_cast<const ImgOperand*>(m_input);
    ImgOperand * output = dynamic_cast<ImgOperand*>(m_output);
    //m_preview_data.d_raw_img_linearized->mapGLImage();
    //m_preview_data.d_rgba_img_demosaiced->mapGLImage();
    assert(input->d_img && output->d_img && m_linearized_img != nullptr &&
        "Input and output cannot be nullptr!");

    (*m_linearize)(
        input->d_img.get(),
        m_linearized_img,
        m_params.linearize_info,
        m_params.d_lut.get(),
        output->d_img.get(),
        m_params.mosaic_info,
        m_params.demosaic_method,
        m_params.d_bayer_pattern_matrix.get(),
        0);
    //m_preview_data.d_raw_img_linearized->unmapGLImage();
    //m_preview_data.d_rgba_img_demosaiced->unmapGLImage();
}

void Debayer::undo()
{
}

void Debayer::DebayerParams::init(napalm::Context & ctx,
                                  const color::LinearizationInfo & lin_info,
                                  const color::MosaicInfo & mos_info)
{
    if (!lin_info.linearization_table.empty())
    {
        d_lut.reset(
            ctx.createBuffer(
                lin_info.linearization_table.size() * 2,
                napalm::MEM_FLAG_READ_ONLY,
                (void*)lin_info.linearization_table.data())
        );
    }
    else
    {
        d_lut.reset();
    }

    if (!mos_info.color_table.empty())
    {
        d_bayer_pattern_matrix.reset(ctx.createBuffer(
            mos_info.color_table.table_data.size(),
            napalm::MEM_FLAG_READ_ONLY | napalm::MEM_FLAG_USE_HOST_PTR,
            (void*)mos_info.color_table.data()));
    }
    else
    {
        d_bayer_pattern_matrix.reset();
    }
    linearize_info = lin_info;
    mosaic_info = mos_info;
}

void Debayer::DebayerParams::reset()
{
    d_lut.reset();
    d_bayer_pattern_matrix.reset();
    mosaic_info = color::MosaicInfo();
    linearize_info = color::LinearizationInfo();
    demosaic_method = cvl::DEMOSAIC_METHOD_DFPD;
}

}
}
