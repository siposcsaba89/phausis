#include "tone_mapping.h"
namespace pl
{
namespace cmd
{

void ToneMapping::Params::reset()
{
    d_tone_mapping_table.reset();
}

ToneMapping::ToneMapping(Params && p, napalm::Context & ctx) : 
    m_params(std::move(p))
{
    m_tone_mapping.reset(new cvl::ToneMapping(ctx));
}

ToneMapping::ToneMapping(napalm::Context & ctx)
{
    m_tone_mapping.reset(new cvl::ToneMapping(ctx));
}

ToneMapping::~ToneMapping()
{
    m_params.reset();
}

ToneMapping::Params & ToneMapping::getParams()
{
    return m_params;
}

void ToneMapping::execute()
{
    const ImgOperand * input = dynamic_cast<const ImgOperand*>(m_input);
    ImgOperand * output = dynamic_cast<ImgOperand*>(m_output);

    (*m_tone_mapping)(
        input->d_img.get(),
        output->d_img.get(),
        m_params.tone_exposure,
        m_params.d_tone_mapping_table.get(),
        m_params.d_Final_RGB.get()
        );
}

void ToneMapping::undo()
{
}

}
}