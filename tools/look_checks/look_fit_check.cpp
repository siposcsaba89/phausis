#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include <nlohmann/json.hpp>
#include <rawio/photo_files.h>
#include "learn_look.h"
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif

using nlohmann::json;

namespace
{
const char * REASONS[]{"unreadable", "other camera", "other style", "small preview", "other shape", "no match", "few samples",
                       "same scene", "extreme"};
const char * RATINGS[]{"good", "provisional", "refused"};

/// The decoder does not tell the colour space of the previews yet, so the list does.
class CheckedPhotos : public rawio::PhotoFiles
{
public:
    model::Result<model::PhotoInfo> readInfo(const model::PhotoId & photo) override
    {
        auto info = PhotoFiles::readInfo(photo);
        if (const auto known = colours.find(photo); info && known != colours.end())
            info->preview_colours = known->second;
        return info;
    }

    std::map<model::PhotoId, model::PreviewColours> colours;
};

double peakMegabytes()
{
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
        return double(counters.PeakWorkingSetSize) / 1e6;
#endif
    return 0.0;
}

lookfit::Parallel onThreads(int count)
{
    return [count](size_t total, const std::function<void(size_t)> & function) {
        std::atomic<size_t> next = 0;
        std::vector<std::jthread> threads;
        for (int i = 0; i < count; ++i)
            threads.emplace_back([&] {
                for (size_t at = next++; at < total; at = next++)
                    function(at);
            });
    };
}

json toJson(const color::CameraLookData & look)
{
    json result;
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            result["matrix_cam_wb_to_srgb"][row].push_back(look.camera_to_srgb(row, column));
    result["tone_curve"] = {{"x", look.curve_x}, {"y", look.curve_y}};
    if (look.colour_stage)
    {
        const auto & k = look.colour_stage->chroma_matrix;
        result["colour_stage"] = {{"luma_weights", look.colour_stage->luma_weights},
                                  {"chroma_matrix_cb_cr", {{k[0], k[1]}, {k[2], k[3]}}},
                                  {"saturation", {{"luma", look.colour_stage->saturation_luma},
                                                  {"gain", look.colour_stage->saturation_gain}}}};
    }
    return result;
}

json toJson(const model::LookError & error)
{
    return {error.mean, error.percentile_95};
}

std::string nameOf(const model::PhotoId & photo)
{
    return photo.path.filename().string();
}

/// Four blocks of 3 x n floats: camera and picture values for the fit and for the test.
void writeSamples(const std::filesystem::path & folder, const lookfit::PreparedPhoto & photo)
{
    std::ofstream file(folder / (nameOf(photo.photo) + ".f32"), std::ios::binary);
    for (const lookfit::Samples * samples : {&photo.samples.fit, &photo.samples.test})
        for (const Eigen::Matrix3Xf * values : {&samples->camera, &samples->picture})
        {
            const float count = float(values->cols());
            file.write(reinterpret_cast<const char *>(&count), sizeof(count));
            file.write(reinterpret_cast<const char *>(values->data()), std::streamsize(values->size() * sizeof(float)));
        }
}
}

int main(int argc, char ** argv)
{
    if (argc < 3)
    {
        std::cerr << "usage: look_fit_check <list of photos> <result.json> [threads] [folder for samples]\n"
                     "The list has one path per line. A tab and AdobeRGB after it tell the colour space of the preview.\n";
        return 2;
    }
    CheckedPhotos source;
    model::LookRequest request;
    std::set<std::string> cameras;
    std::ifstream list(argv[1]);
    for (std::string line; std::getline(list, line);)
    {
        if (line.ends_with('\r'))
            line.pop_back();
        if (line.empty())
            continue;
        if (const size_t tab = line.find('\t'); tab != std::string::npos)
        {
            source.colours[{line.substr(0, tab)}] = model::PreviewColours::AdobeRgb;
            line.resize(tab);
        }
        request.photos.push_back({line});
        if (const auto info = source.readInfo(request.photos.back()))
        {
            cameras.insert(info->metadata.model);
            if (cameras.size() == 1 && !request.picture_style)
                request.picture_style = info->metadata.picture_style;
        }
    }
    request.cameras.assign(cameras.begin(), cameras.end());

    using Clock = std::chrono::steady_clock;
    const auto begin = Clock::now();
    std::atomic<double> preparing = 0.0;
    const auto seconds = [&] { return std::chrono::duration<double>(Clock::now() - begin).count(); };
    const std::atomic<bool> stop = false;
    const auto learned = lookfit::learnLooks(source, request, onThreads(argc > 3 ? std::stoi(argv[3]) : 1), stop,
        [&](const model::LookProgress & progress) {
            if (progress.step == model::LookStep::ComparePhotos)
                preparing = seconds();
        });
    if (!learned)
    {
        std::cerr << learned.error().message << "\n";
        return 1;
    }
    const model::LookReport report = lookfit::makeReport(*learned, request);

    json result{{"cameras", request.cameras}, {"picture_style", request.picture_style.value_or("")},
                {"rating", RATINGS[int(report.rating)]}, {"refusal", report.refusal}, {"seconds_preparing", preparing.load()},
                {"seconds", seconds()}, {"peak_megabytes", peakMegabytes()}, {"skipped", json::object()}, {"scenes", json::array()}};
    for (const model::SkippedPhoto & skipped : report.skipped)
        result["skipped"][nameOf(skipped.photo)] = REASONS[int(skipped.reason)];
    if (report.look)
        result["chosen"] = report.look->colour_stage ? "matrix_stage" : "matrix";
    if (learned->tested)
    {
        for (size_t i = 0; i < learned->scenes.size(); ++i)
            result["scenes"].push_back({{"file", nameOf(learned->scenes[i].photo)},
                                        {"matrix", toJson(learned->tested->errors[i].matrix)},
                                        {"matrix_stage", toJson(learned->tested->errors[i].stage)}});
        result["looks"] = {{"matrix", toJson(lookfit::lookData(learned->tested->looks.matrix, learned->scenes))},
                           {"matrix_stage", toJson(lookfit::lookData(learned->tested->looks.stage, learned->scenes))}};
    }
    if (argc > 4)
        for (const lookfit::PreparedPhoto & photo : learned->scenes)
            writeSamples(argv[4], photo);
    std::ofstream(argv[2]) << result.dump(1);
    return 0;
}
