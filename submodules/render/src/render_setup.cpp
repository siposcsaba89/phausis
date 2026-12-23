#include "render_setup.h"

#include <color/curve.h>
#include <color/profile.h>
#include <model/geometry.h>

namespace render
{
namespace
{
Matrix toRows(const Eigen::Matrix3f & matrix)
{
    Matrix rows;
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            rows[size_t(row) * 3 + column] = matrix(row, column);
    return rows;
}

HueSatTable toTable(const color::HueSatMap & map)
{
    HueSatTable table{int32_t(map.sat_divisions), int32_t(map.hue_divisions), int32_t(map.val_divisions)};
    table.deltas.reserve(map.deltas.size() * 4);
    for (const color::HueSatMap::HSBModify & delta : map.deltas)
        table.deltas.insert(table.deltas.end(), {delta.hue_shift, delta.sat_scale, delta.val_scale, 0.0f});
    return table;
}

Matrix outputToSensor(const model::RenderRequest & request, const color::Geometry & geometry)
{
    const Eigen::Vector2d image = geometry.imageSize().cast<double>();
    const model::Rect & region = request.region;
    const Eigen::Affine2d output_to_image = Eigen::Translation2d(region.x * image.x(), region.y * image.y()) *
        Eigen::Scaling(region.width * image.x() / request.output_size.width, region.height * image.y() / request.output_size.height);
    // the kernels add half a sensor pixel, which has to be along the axes of the image
    const Eigen::Translation2d half(0.5, 0.5);
    const Eigen::Affine2d output_to_sensor = half.inverse() * geometry.imagePixelsToSensor() * half * output_to_image;
    return toRows(output_to_sensor.matrix().cast<float>());
}

std::vector<float> toneCurve(const color::ToneCurve & curve, bool has_look)
{
    if (curve.points.size() >= 2)
    {
        color::TableF table;
        color::calculateLookUpTable(curve.points, table);
        return std::move(table.table_data);
    }
    const float * start = color::getDefaultToneTableData();
    std::vector<float> table(start, start + color::getDefaultToneTableSize() / sizeof(float));
    if (has_look)
    {
        for (size_t i = 0; i < table.size(); ++i)
            table[i] = float(i) / (float(table.size()) - 1.0f);
    }
    return table;
}
}

RenderSetup prepareRender(const model::RenderRequest & request, const model::PhotoInfo & photo)
{
    const color::CameraProfile & profile = *request.profile;
    color::UserCameraProfile user;
    user.color_params.color_temprature = request.white_balance;
    user.color_params.exposure = request.state->tone.exposure;
    user.color_params.shadows = request.state->tone.shadows;
    user.color_params.gain = photo.gain;
    user.color_params.shadow_scale = photo.shadow_scale;
    user.updateCameraProfile(profile);

    RenderSetup setup;
    setup.output_size = request.output_size;
    setup.format = request.format;
    setup.stage_format = request.priority == model::Priority::Export ? StageFormat::UInt16 : StageFormat::Float32;

    setup.output_to_sensor = outputToSensor(request, model::geometryOf(photo, *request.state));
    setup.camera_to_pro_photo = toRows(user.T_RGB_Cam);
    if (!profile.hue_sat_map.empty())
        setup.hue_sat_map = toTable(user.hue_sat_map_I);
    setup.white = user.white();
    setup.black = user.black();
    if (profile.look_table)
        setup.look_table = toTable(*profile.look_table);

    setup.exposure = user.exposure();
    if (profile.look)
    {
        setup.look_curve = profile.look->curve;
        setup.look_stage.assign(profile.look->stage.begin(), profile.look->stage.end());
    }
    setup.tone_curve = toneCurve(request.state->tone.curve, profile.look != nullptr);
    setup.pro_photo_to_output = toRows(user.T_Final_RGB);
    return setup;
}

size_t pixelSize(model::OutputFormat format)
{
    switch (format)
    {
    case model::OutputFormat::Rgb8: return 3;
    case model::OutputFormat::Rgba8: return 4;
    case model::OutputFormat::Rgb16: return 6;
    }
    return 0;
}
}
