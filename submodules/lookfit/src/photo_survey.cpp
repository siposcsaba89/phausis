#include "photo_survey.h"

#include <algorithm>
#include <map>
#include <utility>
#include "progress_report.h"
#include "scene_choice.h"

namespace lookfit
{
namespace
{
const size_t MIN_SCENES = 3;
const size_t MIN_PLAIN_SCENES = 5;
/// A style with fewer plain photos than this part of the most used style is not the one the user wants.
const size_t LEAST_PLAIN_PART = 4;

using Scenes = std::vector<const SceneFacts *>;

struct RatedGroup
{
    model::LookGroup group;
    size_t plain_photos = 0;
};

std::vector<std::string> namesOf(const std::string & camera, const model::LookSurveyRequest & request)
{
    for (const std::vector<std::string> & names : request.same_cameras)
        if (std::ranges::find(names, camera) != names.end())
            return names;
    return {camera};
}

RatedGroup makeGroup(std::vector<std::string> cameras, std::optional<std::string> style, const Scenes & photos)
{
    Scenes plain;
    std::ranges::copy_if(photos, std::back_inserter(plain), &SceneFacts::has_plain_tones);
    Scenes chosen = chooseScenes(plain, model::LookRequest::MAX_PHOTOS);
    if (chosen.size() < MIN_PLAIN_SCENES)
        chosen = chooseScenes(photos, model::LookRequest::MAX_PHOTOS);

    RatedGroup result{{.cameras = std::move(cameras), .picture_style = std::move(style), .photo_count = photos.size()}, plain.size()};
    for (const SceneFacts * scene : chosen)
        result.group.chosen.push_back(scene->photo);
    result.group.may_have_tone_options = !std::ranges::all_of(chosen, &SceneFacts::has_plain_tones);
    result.group.missing = findGaps(chosen);
    return result;
}

/// The groups are sorted, the most used one is first.
std::optional<size_t> suggest(const std::vector<RatedGroup> & groups)
{
    std::optional<size_t> most_used, most_plain;
    for (size_t i = 0; i < groups.size(); ++i)
    {
        if (groups[i].group.chosen.size() < MIN_SCENES)
            continue;
        if (!most_used)
            most_used = i;
        if (!groups[i].group.may_have_tone_options && (!most_plain || groups[i].plain_photos > groups[*most_plain].plain_photos))
            most_plain = i;
    }
    const bool is_plain_usual = most_plain &&
        groups[*most_plain].plain_photos * LEAST_PLAIN_PART >= groups[*most_used].group.photo_count;
    return is_plain_usual ? most_plain : most_used;
}
}

model::Result<model::LookSurvey> surveyPhotos(model::PhotoSource & source, const model::LookSurveyRequest & request,
    const Parallel & parallel, const std::atomic<bool> & stop, const model::LookProgressFunction & progress)
{
    const size_t count = request.photos.size();
    std::vector<std::expected<SceneFacts, model::SkipReason>> facts(count);
    ProgressReport report(progress, model::LookStep::SurveyPhotos, count, 0.0f, 1.0f);
    parallel(count, [&](size_t i) {
        if (stop)
            return;
        facts[i] = readScene(source, request.photos[i]);
        report.finishOne();
    });
    if (stop)
        return std::unexpected(model::Error{model::ErrorCode::Cancelled, "the search for photos was stopped"});

    model::LookSurvey survey;
    std::map<std::pair<std::vector<std::string>, std::optional<std::string>>, Scenes> found;
    for (size_t i = 0; i < count; ++i)
        if (facts[i])
            found[{namesOf(facts[i]->camera, request), facts[i]->picture_style}].push_back(&*facts[i]);
        else
            survey.skipped.push_back({request.photos[i], facts[i].error()});

    std::vector<RatedGroup> groups;
    for (const auto & [name, photos] : found)
        groups.push_back(makeGroup(name.first, name.second, photos));
    std::ranges::stable_sort(groups, std::ranges::greater(), [](const RatedGroup & rated) { return rated.group.photo_count; });
    survey.suggested = suggest(groups);
    for (RatedGroup & rated : groups)
        survey.groups.push_back(std::move(rated.group));
    return survey;
}
}
