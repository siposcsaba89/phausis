#include <raw_light/raw_light.h>
#include <CVLight/cv_light.h>
#include <CVLight/camera_look.h>
#include <color/camera_look.h>
#include <color/conversion.h>
#include <fstream>
#include <plengine/debayer.h>
#include <plengine/hsv_correction.h>
#include <plengine/tone_mapping.h>
#include <cstdio>
#include <cstdlib>
using namespace pl;
static int synthetic(napalm::Context * ctx, char ** v)
{
    const int n = atoi(v[8]);
    color::CameraProfile base, prof; Eigen::Vector3f neutral(0.5f, 1.0f, 0.6f);
    base.calibration_temperatures = {3000.f, 6500.f};
    for (float t : base.calibration_temperatures) base.T_ColorMatrices.push_back(color::colorMatrixFromForward(color::forwardMatrixFromSrgb(Eigen::Matrix3f::Identity()), t, neutral));
    if (!cvl::loadCameraLook(v[4], v[5], base, prof)) { puts("look not loaded"); return 3; }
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
    for (int a = 5; a < c; ++a)
    {
        rl::RawFileLoader l;
        l.parse(v[a]);
        if (l.status() != rl::STATUS_OK) { printf("%s: parse status %d\n", v[a], l.status()); continue; }
        std::string base = std::string(v[3]) + "/" + std::to_string(a - 5) + (looks == "-" ? "b" : "l");
        cv::Mat prev; l.readPreview(prev, 800); int pw, ph; l.getPreviewSize(pw, ph, 800);
        const rl::RawImage & r = l.open(ctx);
        if (l.status() != rl::STATUS_OK || !r.img_data) { printf("%s: open status %d\n", v[a], l.status()); continue; }
        color::CameraProfile prof = r.camera_profiles[0], look; if (looks != "-" && cvl::findCameraLook(looks, r.exif_info.camera_name, prof, look)) prof = look; printf("%s: ", prof.name.c_str());
        color::UserCameraProfile u;
        u.color_params.color_temprature = color::cameraNeutralToXy(r.camera_neutral, prof.T_ColorMatrices[0], prof.T_ColorMatrices[1], prof.calibration_temperatures[0], prof.calibration_temperatures[1]);
        u.color_params.gain = r.stage3_gain; u.color_params.shadow_scale = r.shadow_scale;
        u.updateCameraProfile(prof);
        Eigen::Vector3f w = u.T_PCS_Cam * r.camera_neutral;
        cmd::ImgOperand raw, rgb, p0, p1; auto & aa = r.linearization_info.active_area;
        const int ow = 1200, oh = ow * aa.h / aa.w;
        const auto F = cvl::toNapalm(r.mosaic_info.data_format);
        raw.d_img.reset(ctx->createImg(napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R, F), napalm::ImgRegion(r.bounds.w, r.bounds.h), napalm::MEM_FLAG_READ_WRITE));
        raw.d_img->write(r.img_data, napalm::SYNC_MODE_BLOCKING);
        std::unique_ptr<napalm::Img> lin(ctx->createImg(napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R, F), napalm::ImgRegion(aa.w, aa.h), napalm::MEM_FLAG_READ_WRITE));
        rgb.d_img.reset(ctx->createImg(napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA, F), napalm::ImgRegion(aa.w, aa.h), napalm::MEM_FLAG_READ_WRITE));
        for (auto * q : {&p0, &p1}) q->d_img.reset(ctx->createImg(napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_FLOAT), napalm::ImgRegion(ow, oh), napalm::MEM_FLAG_READ_WRITE));
        cmd::Debayer d(*ctx); cmd::HSVCorrection h(*ctx); cmd::ToneMapping t(*ctx);
        Eigen::Matrix3f T = Eigen::Matrix3f::Identity(); T(0, 0) = float(aa.w) / ow; T(1, 1) = float(aa.h) / oh;
        h.getParams().initRawMatrices(*ctx, T, prof);
        d.getParams().init(*ctx, r.linearization_info, r.mosaic_info); t.getParams().init(*ctx);
        d.setInOut(&raw, &rgb); h.setInOut(&rgb, &p0); t.setInOut(&p0, &p1); d.setLinearizedImage(lin.get());
        d.execute(); ctx->finish(0);
        h.getParams().update(*ctx, prof, u); t.getParams().update(*ctx, u);
        h.execute(); ctx->finish(0); t.execute(); ctx->finish(0);
        cv::Mat out(oh, ow, CV_32FC4); p1.d_img->read(out.data, napalm::SYNC_MODE_BLOCKING);
        cv::Mat o8; out.convertTo(o8, CV_8UC4, 255); cv::cvtColor(o8, o8, cv::COLOR_RGBA2BGR); cv::imwrite(base + "_render.png", o8);
        cv::Scalar m = cv::mean(out);
        if (!prev.empty()) { cv::cvtColor(prev, prev, cv::COLOR_RGB2BGR); cv::imwrite(base + "_camera.png", prev); }
        printf("%s\n  %s pattern %d, preview %dx%d (%dx%d), as shot %.0f K tint %.1f, white->PCS %.4f %.4f %.4f, mean %.3f %.3f %.3f\n", v[a], r.exif_info.camera_name.c_str(), int(r.mosaic_info.pattern), prev.cols, prev.rows, pw, ph,
            u.color_params.color_temprature.temperature(), u.color_params.color_temprature.tint(), w[0]/w[1], 1.f, w[2]/w[1], m[0], m[1], m[2]);
    }
    fflush(stdout);
}
