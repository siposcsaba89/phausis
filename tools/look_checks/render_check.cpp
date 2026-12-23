#include <CVLight/cv_light.h>
#include <color/camera_look.h>
#include <opencv2/opencv.hpp>
#include <rawio/photo_files.h>
#include <rawio/profile_files.h>
#include <color/conversion.h>
#include <fstream>
#include <plengine/debayer.h>
#include <plengine/hsv_correction.h>
#include <plengine/tone_mapping.h>
#include <cstdio>
#include <cstdlib>
#include <iostream>
using namespace pl;
static rawio::ProfileFiles readProfiles(const std::filesystem::path & path)
{
    auto files = rawio::readProfileFiles({&path, 1});
    for (const std::string & problem : files.problems) printf("%s\n", problem.c_str());
    return files;
}
static bool findLook(const color::ProfileStore & profiles, const std::string & camera, const color::CameraProfile & base, color::CameraProfile & look)
{
    for (const color::ProfileInfo & info : profiles.list(camera))
        if (info.camera_default)
            if (auto found = profiles.build(info.id, base)) { look = *found; return true; }
    return false;
}
static int synthetic(napalm::Context * ctx, char ** v)
{
    const int n = atoi(v[8]);
    color::CameraProfile base, prof; Eigen::Vector3f neutral(0.5f, 1.0f, 0.6f);
    base.calibration_temperatures = {3000.f, 6500.f};
    for (float t : base.calibration_temperatures) base.T_ColorMatrices.push_back(color::colorMatrixFromForward(color::forwardMatrixFromSrgb(Eigen::Matrix3f::Identity()), t, neutral));
    if (!findLook(*readProfiles(v[4]).store, v[5], base, prof)) { puts("look not loaded"); return 3; }
    color::UserCameraProfile u; u.color_params.gain = 1; u.color_params.shadow_scale = 1; u.color_params.exposure = float(atof(v[9]));
    u.updateCameraProfile(prof, neutral);
    std::cout << "white " << u.camera_white.transpose() << std::endl;
    std::vector<float> data(n * n * 4); std::ifstream(v[6], std::ios::binary).read((char*)data.data(), data.size() * 4);
    cmd::ImgOperand a, b, o;
    for (auto * q : {&a, &b, &o}) q->d_img.reset(ctx->createImg(napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_FLOAT), napalm::ImgRegion(n, n), napalm::MEM_FLAG_READ_WRITE));
    a.d_img->write(data.data(), napalm::SYNC_MODE_BLOCKING);
    cmd::HSVCorrection h(*ctx); cmd::ToneMapping t(*ctx);
    h.getParams().initRawMatrices(*ctx, Eigen::Matrix3f::Identity(), prof); t.getParams().init(*ctx);
    h.setInOut(&a, &b); t.setInOut(&b, &o); h.getParams().update(*ctx, prof, u); t.getParams().update(*ctx, u);
    h.execute(); ctx->finish(0); t.execute(); ctx->finish(0);
    o.d_img->read(data.data(), napalm::SYNC_MODE_BLOCKING);
    std::ofstream(v[7], std::ios::binary).write((char*)data.data(), data.size() * 4);
    return 0;
}
int main(int c, char ** v)
{
    napalm::Context * ctx = napalm::createContext("OpenCL", atoi(v[1]), atoi(v[2]), 2);
    if (!ctx) { puts("no context"); return 9; }
    if (std::string(v[3]) == "syn") return synthetic(ctx, v);
    const std::string looks = v[4];
    const rawio::ProfileFiles profiles = looks == "-" ? rawio::readProfileFiles({}) : readProfiles(looks);
    rawio::PhotoFiles photos;
    for (int a = 5; a < c; ++a)
    {
        const auto info = photos.readInfo({v[a]});
        const auto samples = photos.readSensorData({v[a]});
        if (!info || !samples) { printf("%s\n", (info ? samples.error() : info.error()).message.c_str()); continue; }
        std::string base = std::string(v[3]) + "/" + std::to_string(a - 5) + (looks == "-" ? "b" : "l");
        auto preview = photos.readPreview({v[a]}, 800);
        cv::Mat prev; if (preview) prev = cv::Mat(preview->size.height, preview->size.width, CV_8UC3, preview->pixels.data());
        const model::SensorInfo & r = info->sensor;
        color::CameraProfile prof = info->own_profiles[0], look; if (findLook(*profiles.store, info->metadata.model, prof, look)) prof = look; printf("%s: ", prof.name.c_str());
        color::UserCameraProfile u;
        u.color_params.color_temprature = color::asShotWhiteBalance(info->as_shot_neutral, prof);
        u.color_params.gain = info->gain; u.color_params.shadow_scale = info->shadow_scale;
        u.updateCameraProfile(prof);
        Eigen::Vector3f w = u.T_PCS_Cam * info->as_shot_neutral.value_or(u.camera_white);
        cmd::ImgOperand raw, rgb, p0, p1; auto & aa = r.linearization.active_area;
        const int ow = 1200, oh = ow * aa.h / aa.w;
        const auto F = cvl::toNapalm(r.mosaic.data_format);
        raw.d_img.reset(ctx->createImg(napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R, F), napalm::ImgRegion(r.size.width, r.size.height), napalm::MEM_FLAG_READ_WRITE));
        raw.d_img->write(samples->data(), napalm::SYNC_MODE_BLOCKING);
        std::unique_ptr<napalm::Img> lin(ctx->createImg(napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R, F), napalm::ImgRegion(aa.w, aa.h), napalm::MEM_FLAG_READ_WRITE));
        rgb.d_img.reset(ctx->createImg(napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA, F), napalm::ImgRegion(aa.w, aa.h), napalm::MEM_FLAG_READ_WRITE));
        for (auto * q : {&p0, &p1}) q->d_img.reset(ctx->createImg(napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_FLOAT), napalm::ImgRegion(ow, oh), napalm::MEM_FLAG_READ_WRITE));
        cmd::Debayer d(*ctx); cmd::HSVCorrection h(*ctx); cmd::ToneMapping t(*ctx);
        Eigen::Matrix3f T = Eigen::Matrix3f::Identity(); T(0, 0) = float(aa.w) / ow; T(1, 1) = float(aa.h) / oh;
        h.getParams().initRawMatrices(*ctx, T, prof);
        d.getParams().init(*ctx, r.linearization, r.mosaic); t.getParams().init(*ctx);
        d.setInOut(&raw, &rgb); h.setInOut(&rgb, &p0); t.setInOut(&p0, &p1); d.setLinearizedImage(lin.get());
        d.execute(); ctx->finish(0);
        h.getParams().update(*ctx, prof, u); t.getParams().update(*ctx, u);
        h.execute(); ctx->finish(0); t.execute(); ctx->finish(0);
        cv::Mat out(oh, ow, CV_32FC4); p1.d_img->read(out.data, napalm::SYNC_MODE_BLOCKING);
        cv::Mat o8; out.convertTo(o8, CV_8UC4, 255); cv::cvtColor(o8, o8, cv::COLOR_RGBA2BGR); cv::imwrite(base + "_render.png", o8);
        cv::Scalar m = cv::mean(out);
        if (!prev.empty()) { cv::cvtColor(prev, prev, cv::COLOR_RGB2BGR); cv::imwrite(base + "_camera.png", prev); }
        printf("%s\n  %s pattern %d, preview %dx%d, as shot %.0f K tint %.1f, white->PCS %.4f %.4f %.4f, mean %.3f %.3f %.3f\n", v[a], info->metadata.model.c_str(), int(r.mosaic.pattern), prev.cols, prev.rows,
            u.color_params.color_temprature.temperature(), u.color_params.color_temprature.tint(), w[0]/w[1], 1.f, w[2]/w[1], m[0], m[1], m[2]);
    }
    fflush(stdout);
}
