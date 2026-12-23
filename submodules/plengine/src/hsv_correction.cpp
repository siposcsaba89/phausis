#include <plengine/hsv_correction.h>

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

void HSVCorrection::Params::update(
    napalm::Context & ctx,
    const color::CameraProfile & cam_prof, 
    const color::UserCameraProfile & usr_cam_prof)
{
    if (!cam_prof.hue_sat_map.empty())
    {
        if (!d_hue_sat_map_corr ||
            d_hue_sat_map_corr->img_size.x != usr_cam_prof.hue_sat_map_I.sat_divisions ||
            d_hue_sat_map_corr->img_size.y != usr_cam_prof.hue_sat_map_I.hue_divisions ||
            d_hue_sat_map_corr->img_size.z != usr_cam_prof.hue_sat_map_I.val_divisions)
        {
            d_hue_sat_map_corr.reset(ctx.createImg(
                napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_FLOAT, napalm::IMAGE_TYPE_IMAGE3D),
                napalm::ImgRegion(usr_cam_prof.hue_sat_map_I.sat_divisions,
                                  usr_cam_prof.hue_sat_map_I.hue_divisions,
                                  usr_cam_prof.hue_sat_map_I.val_divisions)));
        }
        d_hue_sat_map_corr->write(
            usr_cam_prof.hue_sat_map_I.deltas.data(), napalm::SYNC_MODE_BLOCKING);
    }
    else
    {
        // new profile has no hue/sat map: do not reuse the previous camera's map
        d_hue_sat_map_corr.reset();
    }
    black = usr_cam_prof.black();
    min_black = usr_cam_prof.black();
    white = usr_cam_prof.white();
    T_RGB_cam = (usr_cam_prof.T_RGB_Cam).transpose();
    if (d_RGB_cam)
        d_RGB_cam->write(T_RGB_cam.data(), napalm::SYNC_MODE_BLOCKING);
}

void HSVCorrection::Params::initRawMatrices(napalm::Context & ctx,
    const Eigen::Matrix3f & T_Sensor_Preview,
    const color::CameraProfile & cam_prof)
{
    if (!d_T_Sensor_Preview)
        d_T_Sensor_Preview.reset(
            ctx.createBuffer(3 * 3 * sizeof(float),
                napalm::MEM_FLAG_READ_ONLY));
    d_T_Sensor_Preview->write(
        T_Sensor_Preview.data(), napalm::SYNC_MODE_BLOCKING); // caller's matrix is a temporary

    if (!d_RGB_cam)
        d_RGB_cam.reset(
            ctx.createBuffer(3 * 3 * sizeof(float),
                napalm::MEM_FLAG_READ_ONLY));

    if (cam_prof.look_table)
    {
        auto & lt = cam_prof.look_table;
        if (!d_look_table2 ||
            d_look_table2->img_size.x != lt->sat_divisions ||
            d_look_table2->img_size.y != lt->hue_divisions ||
            d_look_table2->img_size.z != lt->val_divisions)
        {
            d_look_table2.reset(ctx.createImg(
                napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_FLOAT, napalm::IMAGE_TYPE_IMAGE3D),
                napalm::ImgRegion(lt->sat_divisions, lt->hue_divisions, lt->val_divisions)));
        }
        d_look_table2->write(lt->deltas.data(), napalm::SYNC_MODE_BLOCKING);
    }
    else
    {
        d_look_table2.reset();
    }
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
