#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <stdexcept>
#include <string>
#include <vector>
#include <color/camera_look.h>
#include <color/conversion.h>
#include <model/geometry.h>
#include <opencv2/opencv.hpp>
#include <rawio/photo_files.h>
#include <rawio/profile_files.h>
#include <render/gpu_renderer.h>
#include "napalm_gpu.h"

namespace
{
const int WIDTH = 1200;

rawio::ProfileFiles readProfiles(const std::filesystem::path & path)
{
    auto files = rawio::readProfileFiles({&path, 1});
    for (const std::string & problem : files.problems)
        printf("%s\n", problem.c_str());
    return files;
}

bool findLook(const color::ProfileStore & profiles, const std::string & camera, color::CameraProfile & profile)
{
    for (const color::ProfileInfo & info : profiles.list(camera))
    {
        if (!info.camera_default)
            continue;
        if (auto found = profiles.build(info.id, profile))
        {
            profile = *found;
            return true;
        }
    }
    return false;
}

model::RenderRequest makeRequest(const color::CameraProfile & profile, const std::optional<Eigen::Vector3f> & neutral, model::Size size)
{
    model::RenderRequest request;
    request.state = std::make_shared<const model::EditState>();
    request.profile = std::make_shared<const color::CameraProfile>(profile);
    request.white_balance = color::asShotWhiteBalance(neutral, profile);
    request.output_size = size;
    request.format = model::OutputFormat::Rgb16;
    return request;
}

/// Camera colours from a file go through the colour and tone steps.
int renderColours(char ** v)
{
    const int n = atoi(v[6]);
    const size_t count = size_t(n) * n;
    const Eigen::Vector3f neutral(0.5f, 1.0f, 0.6f);
    color::CameraProfile profile;
    profile.calibration_temperatures = {3000.0f, 6500.0f};
    for (const float t : profile.calibration_temperatures)
        profile.T_ColorMatrices.push_back(
            color::colorMatrixFromForward(color::forwardMatrixFromSrgb(Eigen::Matrix3f::Identity()), t, neutral));
    if (!findLook(*readProfiles(v[2]).store, v[3], profile))
        throw std::runtime_error("look not loaded");

    std::vector<float> values(count * 4);
    std::ifstream(v[4], std::ios::binary).read(reinterpret_cast<char *>(values.data()), values.size() * sizeof(float));
    std::vector<uint16_t> colours(values.size());
    for (size_t i = 0; i < values.size(); ++i)
        colours[i] = uint16_t(values[i] * 65535.0f + 0.5f);

    model::RenderRequest request = makeRequest(profile, neutral, {n, n});
    model::EditState state;
    state.tone.exposure = float(atof(v[7]));
    request.state = std::make_shared<const model::EditState>(state);

    render::NapalmGpu gpu({});
    const auto photo = gpu.loadDemosaiced({n, n}, colours);
    std::vector<uint16_t> pixels(count * 3);
    model::PhotoInfo info;
    info.sensor.linearization.active_area = {0, 0, n, n};
    gpu.render(*photo, render::prepareRender(request, info), {0, n}, std::as_writable_bytes(std::span(pixels)), nullptr);
    for (size_t i = 0; i < count; ++i)
    {
        for (size_t c = 0; c < 3; ++c)
            values[i * 4 + c] = pixels[i * 3 + c] / 65535.0f;
        values[i * 4 + 3] = 1.0f;
    }
    std::ofstream(v[5], std::ios::binary).write(reinterpret_cast<const char *>(values.data()), values.size() * sizeof(float));
    return 0;
}

void renderPhoto(model::Renderer & renderer, model::PhotoSource & photos, const color::ProfileStore & profiles,
    const model::PhotoId & photo, const std::string & out)
{
    const auto info = photos.readInfo(photo);
    if (!info)
        throw std::runtime_error(info.error().message);
    color::CameraProfile profile = info->own_profiles[0];
    findLook(profiles, info->metadata.model, profile);

    const Eigen::Vector2i size = model::geometryOf(*info, {}).imageSize();
    model::RenderRequest request = makeRequest(profile, info->as_shot_neutral, {WIDTH, WIDTH * size.y() / size.x()});
    request.photo = photo;
    std::promise<model::Result<model::RenderResult>> promise;
    renderer.render(request, [&](model::Result<model::RenderResult> result) { promise.set_value(std::move(result)); });
    auto result = promise.get_future().get();
    if (!result)
        throw std::runtime_error(result.error().message);

    cv::Mat image(result->image.size.height, WIDTH, CV_16UC3, result->image.pixels.data()), bgr;
    const cv::Scalar mean = cv::mean(image) / 65535.0;
    image.convertTo(bgr, CV_8U, 1.0 / 257.0);
    cv::cvtColor(bgr, bgr, cv::COLOR_RGB2BGR);
    cv::imwrite(out + "_render.png", bgr);

    auto preview = photos.readPreview(photo, 800);
    if (preview)
    {
        cv::cvtColor(cv::Mat(preview->size.height, preview->size.width, CV_8UC3, preview->pixels.data()), bgr, cv::COLOR_RGB2BGR);
        switch (info->orientation)
        {
        case color::Orientation::Rotate90: cv::rotate(bgr, bgr, cv::ROTATE_90_CLOCKWISE); break;
        case color::Orientation::Rotate180: cv::rotate(bgr, bgr, cv::ROTATE_180); break;
        case color::Orientation::Rotate270: cv::rotate(bgr, bgr, cv::ROTATE_90_COUNTERCLOCKWISE); break;
        default: break;
        }
        cv::imwrite(out + "_camera.png", bgr);
    }

    color::UserCameraProfile user;
    user.color_params.color_temprature = request.white_balance;
    user.updateCameraProfile(profile);
    const Eigen::Vector3f white = user.T_PCS_Cam * info->as_shot_neutral.value_or(user.camera_white);
    printf("%s: %s\n  %s pattern %d, as shot %.0f K tint %.1f, white->PCS %.4f %.4f %.4f, mean %.3f %.3f %.3f\n", profile.name.c_str(),
        photo.path.string().c_str(), info->metadata.model.c_str(), int(info->sensor.mosaic.pattern), request.white_balance.temperature(),
        request.white_balance.tint(), white[0] / white[1], 1.0f, white[2] / white[1], mean[0], mean[1], mean[2]);
}
}

int main(int c, char ** v)
{
    try
    {
        if (c == 8 && std::string(v[1]) == "syn")
            return renderColours(v);
        if (c < 4)
        {
            puts("render_check <out dir> <profiles dir or -> <raw files>...\n"
                 "render_check syn <look.json> <camera> <in.f32> <out.f32> <n> <exposure>");
            return 2;
        }
        const std::string looks = v[2];
        const rawio::ProfileFiles profiles = looks == "-" ? rawio::readProfileFiles({}) : readProfiles(looks);
        const auto photos = std::make_shared<rawio::PhotoFiles>();
        render::GpuRenderer renderer(photos);
        for (int a = 3; a < c; ++a)
            renderPhoto(renderer, *photos, *profiles.store, {v[a]}, std::string(v[1]) + "/" + std::to_string(a - 3) + (looks == "-" ? "b" : "l"));
        return 0;
    }
    catch (const std::exception & e)
    {
        printf("%s\n", e.what());
        return 3;
    }
}
