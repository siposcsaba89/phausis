#include <plengine/tone_mapping.h>

namespace pl
{
namespace cmd
{
void ToneMapping::Params::init(const napalm::Context & ctx)
{
    tone_table.width = int(cvl::getDefaultToneTableSize() / sizeof(float));
    tone_table.table_data.resize(tone_table.width);
    tone_table.height = 1;
    memcpy(tone_table.data(),
           cvl::getDefaultToneTableData(), tone_table.width * sizeof(float));
    if (!d_tone_mapping_table ||
        d_tone_mapping_table->img_size.x != tone_table.width)
    {
        d_tone_mapping_table.reset(
            ctx.createImg(
                napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_INTENSITY, napalm::DATA_TYPE_FLOAT, napalm::IMAGE_TYPE_IMAGE1D),
                napalm::ImgRegion(tone_table.width)));
    }
    d_tone_mapping_table->write(
        tone_table.data(), napalm::SYNC_MODE_ASYNC);
}
void ToneMapping::Params::reset()
{
    d_tone_mapping_table.reset();
}

void ToneMapping::Params::update(
    const napalm::Context & ctx,
    const cvl::UserCameraProfile & usr_cam_prof)
{
    tone_exposure = usr_cam_prof.exposure();
    T_final_RGB = (usr_cam_prof.T_Final_RGB).transpose();
    d_Final_RGB->write(T_final_RGB.data(), napalm::SYNC_MODE_ASYNC);
    if (usr_cam_prof.color_params.tone_control_points.size() >= 2)
        cvl::calculateLookUpTable(usr_cam_prof.color_params.tone_control_points,
                                  tone_table);
    //update tone table
    {
        if (!d_tone_mapping_table ||
            d_tone_mapping_table->img_size.x != tone_table.width)
        {
            d_tone_mapping_table.reset(
                ctx.createImg(
                    napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_INTENSITY, napalm::DATA_TYPE_FLOAT, napalm::IMAGE_TYPE_IMAGE1D),
                    napalm::ImgRegion(tone_table.width)));
        }
        d_tone_mapping_table->write(
            tone_table.data(), napalm::SYNC_MODE_ASYNC);
    }

}

void ToneMapping::Params::updateToneMapping(
    const std::vector<Eigen::Vector2f> & curve_control_points,
    napalm::Context & ctx)
{
}

ToneMapping::ToneMapping(Params && p, napalm::Context & ctx) : 
    m_params(std::move(p))
{
    m_tone_mapping.reset(new cvl::ToneMapping(ctx));
    m_params.d_Final_RGB.reset(
        ctx.createBuffer(3 * 3 * sizeof(float),
                            napalm::MEM_FLAG_READ_ONLY));
}

ToneMapping::ToneMapping(napalm::Context & ctx)
{
    m_tone_mapping.reset(new cvl::ToneMapping(ctx));
    m_params.d_Final_RGB.reset(
        ctx.createBuffer(3 * 3 * sizeof(float),
                         napalm::MEM_FLAG_READ_ONLY));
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