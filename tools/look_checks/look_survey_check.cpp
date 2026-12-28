#include <atomic>
#include <chrono>
#include <fstream>
#include <iostream>
#include <map>
#include <string>
#include <thread>
#include <vector>
#include <lookfit/camera_look_fitter.h>
#include <core/file_system.h>
#include <rawio/photo_files.h>

namespace
{
const char * REASONS[]{"unreadable", "other camera", "other style", "small preview", "other shape", "no match", "few samples",
                       "same scene", "extreme", "converted file", "monochrome", "creative filter", "unknown colours"};
const char * GAPS[]{"bright outdoor", "other light", "blue sky", "green plants", "red or orange", "skin", "bright areas", "dark areas"};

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
}

int main(int argc, char ** argv)
{
    if (argc < 3)
    {
        std::cerr << "usage: look_survey_check <list of photos> <list of chosen photos> [threads]\n"
                     "Both lists have one path per line. The second one is written, for look_fit_check.\n";
        return 2;
    }
    model::LookSurveyRequest request;
    std::ifstream list(argv[1]);
    for (std::string line; std::getline(list, line);)
    {
        if (line.ends_with('\r'))
            line.pop_back();
        if (!line.empty())
            request.photos.push_back({line});
    }
    lookfit::CameraLookFitter fitter(std::make_shared<rawio::PhotoFiles>(core::opener(std::make_shared<core::DiskFileSystem>())), onThreads(argc > 3 ? std::stoi(argv[3]) : 1));
    const std::atomic<bool> stop = false;
    const auto begin = std::chrono::steady_clock::now();
    const auto survey = fitter.survey(request, stop, {});
    if (!survey)
    {
        std::cerr << survey.error().message << "\n";
        return 1;
    }
    std::cout << request.photos.size() << " photos in "
              << std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() << " s\n";
    for (size_t i = 0; i < survey->groups.size(); ++i)
    {
        const model::LookGroup & group = survey->groups[i];
        std::cout << (survey->suggested == i ? "* " : "  ") << group.cameras.front() << ", " << group.picture_style.value_or("unknown style")
                  << ": " << group.photo_count << " photos, " << group.chosen.size() << " chosen"
                  << (group.may_have_tone_options ? ", tone options" : "") << "; missing:";
        for (const model::LookGap gap : group.missing)
            std::cout << " [" << GAPS[int(gap)] << "]";
        std::cout << "\n";
    }
    std::map<std::string, int> reasons;
    for (const model::SkippedPhoto & skipped : survey->skipped)
        ++reasons[REASONS[int(skipped.reason)]];
    for (const auto & [reason, count] : reasons)
        std::cout << "  left out, " << reason << ": " << count << "\n";
    std::ofstream chosen(argv[2]);
    if (survey->suggested)
        for (const model::PhotoId & photo : survey->groups[*survey->suggested].chosen)
            chosen << photo.path.string() << "\n";
    return 0;
}
