#include <plengine/tone_mapping.h>

namespace pl
{
namespace cmd
{
namespace
{
void setDefaultToneTable(color::TableF & table)
{
    table.width = int(color::getDefaultToneTableSize() / sizeof(float));
    table.table_data.resize(table.width);
    table.height = 1;
    memcpy(table.data(),
           color::getDefaultToneTableData(), table.width * sizeof(float));
}

void setIdentityToneTable(color::TableF & table)
{
    setDefaultToneTable(table);
    for (int i = 0; i < int(table.width); ++i)
        table.table_data[i] = i / (table.width - 1.0f);
}
}

void ToneMapping::Params::init(const napalm::Context & ctx)
{
    setDefaultToneTable(tone_table);
    if (!d_tone_mapping_table ||
        d_tone_mapping_table->img_size.x != tone_table.width)
    {
        d_tone_mapping_table.reset(
            ctx.createImg(
                napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R, napalm::DATA_TYPE_FLOAT, napalm::IMAGE_TYPE_IMAGE1D),
                napalm::ImgRegion(tone_table.width)));
    }
    d_tone_mapping_table->write(
        tone_table.data(), napalm::SYNC_MODE_ASYNC);
}
void ToneMapping::Params::reset()
{
    d_tone_mapping_table.reset();
    d_look_curve.reset();
    d_look_stage.reset();
}

void ToneMapping::Params::update(
    const napalm::Context & ctx,
    const color::UserCameraProfile & usr_cam_prof)
{
    tone_exposure = usr_cam_prof.exposure();
    T_final_RGB = (usr_cam_prof.T_Final_RGB).transpose();
    d_Final_RGB->write(T_final_RGB.data(), napalm::SYNC_MODE_ASYNC);
    const color::CameraLook * look = usr_cam_prof.camera_profile->look.get();
    if (usr_cam_prof.color_params.tone_control_points.size() >= 2)
        color::calculateLookUpTable(usr_cam_prof.color_params.tone_control_points,
                                  tone_table);
    else if (look)
        setIdentityToneTable(tone_table);
    else
        setDefaultToneTable(tone_table);

    d_look_curve.reset();
    d_look_stage.reset();
    if (look)
    {
        d_look_curve.reset(ctx.createImg(
            napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R, napalm::DATA_TYPE_FLOAT, napalm::IMAGE_TYPE_IMAGE1D),
            napalm::ImgRegion(int(look->curve.size()))));
        d_look_curve->write(look->curve.data(), napalm::SYNC_MODE_BLOCKING);
        d_look_stage.reset(ctx.createBuffer(look->stage.size() * sizeof(float), napalm::MEM_FLAG_READ_ONLY));
        d_look_stage->write(look->stage.data(), napalm::SYNC_MODE_BLOCKING);
    }
    //update tone table
    {
        if (!d_tone_mapping_table ||
            d_tone_mapping_table->img_size.x != tone_table.width)
        {
            d_tone_mapping_table.reset(
                ctx.createImg(
                    napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R, napalm::DATA_TYPE_FLOAT, napalm::IMAGE_TYPE_IMAGE1D),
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

    if (m_params.d_look_curve)
    {
        m_tone_mapping->applyLook(
            input->d_img.get(),
            output->d_img.get(),
            m_params.tone_exposure,
            m_params.d_look_curve.get(),
            m_params.d_look_stage.get(),
            m_params.d_tone_mapping_table.get(),
            m_params.d_Final_RGB.get());
        return;
    }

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