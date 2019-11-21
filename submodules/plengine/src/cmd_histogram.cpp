#include <plengine/cmd_histogram.h>

namespace pl
{
namespace cmd
{

Histogram::Histogram(Params && p, napalm::Context & ctx) : 
    m_params(std::move(p))
{
    m_histogram.reset(new cvl::Histogram(ctx));
}

Histogram::Histogram(napalm::Context & ctx)
{
    m_histogram.reset(new cvl::Histogram(ctx));
}

Histogram::~Histogram()
{
}

napalm::Buffer * Histogram::getHistogram()
{
    return m_histogram->getHistogram();
}

Histogram::Params & Histogram::getParams()
{
    return m_params;
}

void Histogram::execute()
{
    const ImgOperand * input = dynamic_cast<const ImgOperand*>(m_input);
    //ImgOperand * output = dynamic_cast<ImgOperand*>(m_output);

    (*m_histogram)(input->d_img.get());
}

void Histogram::undo()
{
}

}
}