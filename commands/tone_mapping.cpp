#include "tone_mapping.h"
namespace pl
{
namespace cmd
{

void ToneMapping::Params::reset()
{
    d_tone_mapping_table.reset();
}

ToneMapping::ToneMapping(Params && p) : m_params(std::move(p))
{
}

ToneMapping::ToneMapping()
{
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
        input->d_img,
        output->d_img,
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