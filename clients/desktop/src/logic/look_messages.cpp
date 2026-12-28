#include "logic/look_messages.h"

#include <algorithm>
#include <map>
#include <utility>
#include <core/file_system.h>
#include "logic/log_error.h"
#include "logic/messages.h"

namespace desktop
{
namespace
{
/// A smaller difference between two looks is chance.
constexpr float CLEARLY_BETTER = 0.3f;

std::string_view textOf(model::LookGap gap)
{
    using enum model::LookGap;
    switch (gap)
    {
    case BrightOutdoor: return "gap.bright_outdoor";
    case OtherLight: return "gap.other_light";
    case BlueSky: return "gap.blue_sky";
    case GreenPlants: return "gap.green_plants";
    case RedOrOrange: return "gap.red_or_orange";
    case Skin: return "gap.skin";
    case BrightAreas: return "gap.bright_areas";
    case DarkAreas: return "gap.dark_areas";
    }
    std::unreachable();
}

std::string_view textOf(model::SkipReason reason)
{
    using enum model::SkipReason;
    switch (reason)
    {
    case Unreadable: return "skip.unreadable";
    case OtherCamera: return "skip.other_camera";
    case OtherStyle: return "skip.other_style";
    case SmallPreview: return "skip.small_preview";
    case OtherShape: return "skip.other_shape";
    case NoMatch: return "skip.no_match";
    case FewSamples: return "skip.few_samples";
    case SameScene: return "skip.same_scene";
    case Extreme: return "skip.extreme";
    case ConvertedFile: return "skip.converted_file";
    case Monochrome: return "skip.monochrome";
    case CreativeFilter: return "skip.creative_filter";
    case UnknownColours: return "skip.unknown_colours";
    case OtherSensor: return "skip.other_sensor";
    }
    std::unreachable();
}

bool isClearlyBetter(const model::LookReport & report)
{
    return report.present_error && report.error.mean + CLEARLY_BETTER <= report.present_error->mean;
}

std::string whyRefused(const Texts & texts, const model::LookReport & report)
{
    if (report.scenes.empty())
        return texts("look.refused_few");
    if (!report.refusal.empty())
        return texts("look.refused_colours");
    return texts("look.refused_different", {{"number", texts.number(report.error.mean, 1)}});
}
}

std::string styleName(const Texts & texts, const std::optional<std::string> & style)
{
    return style ? *style : texts("look.unknown_style");
}

std::string nameOfPhotos(const Texts & texts, const std::vector<std::string> & cameras, const std::optional<std::string> & style)
{
    const std::string camera = cameras.empty() ? std::string() : cameras.front();
    return style ? texts("look.camera_and_style", {{"camera", camera}, {"style", *style}}) : camera;
}

std::string firstLabel(const Texts & texts, const std::optional<std::string> & style)
{
    return style ? texts("look.my_look_in_style", {{"style", *style}}) : texts("look.my_look");
}

bool canLearn(const model::LookGroup & group)
{
    return group.chosen.size() >= model::LookRequest::MIN_SCENES;
}

std::string describeGroup(const Texts & texts, const model::LookGroup & group)
{
    if (!canLearn(group))
        return texts("look.too_few");
    std::string text = texts("look.chosen", {{"count", texts.count(group.chosen.size())}, {"all", texts.count(group.photo_count)}});
    return group.may_have_tone_options ? text + " " + texts("look.tone_options") : text;
}

std::string whatWouldHelp(const Texts & texts, const model::LookGroup & group)
{
    std::string text;
    for (const model::LookGap gap : group.missing)
        text += (text.empty() ? "" : ", ") + texts(textOf(gap));
    return text;
}

std::string describeStage(const Texts & texts, const core::JobStage & stage)
{
    const auto counted = [&](std::string_view key) {
        return texts(key, {{"done", texts.count(stage.done)}, {"count", texts.count(stage.total)}});
    };
    switch (stage.activity)
    {
    case core::JobActivity::None: return {};
    case core::JobActivity::SurveyPhotos: return counted("look.looking_at");
    case core::JobActivity::ComparePhotos: return counted("look.comparing");
    case core::JobActivity::CalculateLook: return counted("look.calculating");
    }
    std::unreachable();
}

bool isRecommended(const core::LearnedLook & learned)
{
    return learned.report.rating == model::LookRating::Good && learned.saved && learned.saved->picture_style &&
        (!learned.present || isClearlyBetter(learned.report));
}

DialogContent describeLearned(const Texts & texts, const core::LearnedLook & learned)
{
    const model::LookReport & report = learned.report;
    DialogContent content;
    if (learned.saved)
    {
        content.title = texts("look.result_title", {{"name", nameOfPhotos(texts, learned.saved->cameras, learned.saved->picture_style)}});
        content.lines.push_back(texts(report.rating == model::LookRating::Good ? "look.good" : "look.provisional"));
        if (learned.present)
            content.lines.push_back(texts(!report.present_error ? "look.not_comparable" : isClearlyBetter(report) ? "look.better" :
                "look.not_better"));
        content.lines.push_back(texts(learned.saved->picture_style ? "look.edited_stay" : "look.no_style"));
        content.fields.push_back({.label = texts("look.difference"),
            .note = texts.counted("look.difference_note", report.scenes.size()), .value = texts.number(report.error.mean, 1)});
        if (report.present_error)
            content.fields.push_back({.label = texts("look.present"),
                .value = texts("look.present_value", {{"number", texts.number(report.present_error->mean, 1)}, {"name", learned.present->label}})});
    }
    else
    {
        content.title = texts("look.refused_title");
        content.lines = {whyRefused(texts, report), texts("look.nothing_saved")};
    }
    if (const std::string help = learned.group ? whatWouldHelp(texts, *learned.group) : std::string(); !help.empty())
        content.fields.push_back({.label = texts("look.would_help"), .value = help});
    return content;
}

std::vector<DialogRow> describeSkipped(const Texts & texts, std::vector<model::SkippedPhoto> skipped)
{
    std::ranges::stable_sort(skipped, {}, &model::SkippedPhoto::reason);
    std::vector<DialogRow> rows;
    for (const model::SkippedPhoto & photo : skipped)
        rows.push_back({.label = fileName(photo.photo), .value = texts(textOf(photo.reason))});
    return rows;
}

std::vector<DialogRow> countSkipped(const Texts & texts, const std::vector<model::SkippedPhoto> & skipped)
{
    std::map<model::SkipReason, size_t> counts;
    for (const model::SkippedPhoto & photo : skipped)
        ++counts[photo.reason];
    std::vector<DialogRow> rows;
    for (const auto & [reason, count] : counts)
        rows.push_back({.label = texts(textOf(reason)), .value = texts.count(count)});
    return rows;
}

std::string describeSaved(const Texts & texts, const model::SavedLook & look)
{
    std::string text = nameOfPhotos(texts, look.cameras, look.picture_style);
    if (look.scenes && *look.scenes > 0 && look.error)
        text += ". " + texts.counted("look.learned_from", uint64_t(*look.scenes), {{"number", texts.number(*look.error, 1)}});
    return look.is_provisional ? text + " " + texts("look.is_provisional") : text;
}

Message lookInUse(const model::SavedLook & look)
{
    return [look](const Texts & texts) {
        return texts("look.in_use_now", {{"name", nameOfPhotos(texts, look.cameras, look.picture_style)}});
    };
}

Message aboutLook(std::string_view key, const model::SavedLook & look)
{
    return [key, label = look.label](const Texts & texts) { return texts(key, {{"name", label}}); };
}

Message lookFilesLeftOut(size_t count)
{
    return [count](const Texts & texts) { return texts.counted("look.files_left_out", count); };
}

Message whyNotLearned(const model::Error & error)
{
    logError("No look was learned", error);
    switch (error.code)
    {
    case model::ErrorCode::Busy: return simple("look.busy");
    case model::ErrorCode::NotFound: return simple("error.folder_not_found");
    case model::ErrorCode::AccessDenied: return simple("error.no_permission");
    default: return simple("error.drive");
    }
}

Message whyNotAdded(const model::Error & error)
{
    logError("The look was not added", error);
    switch (error.code)
    {
    case model::ErrorCode::AlreadyExists: return simple("look.there_already");
    case model::ErrorCode::InvalidValue:
    case model::ErrorCode::Corrupt:
    case model::ErrorCode::Unsupported: return simple("look.not_a_look");
    case model::ErrorCode::AccessDenied: return simple("error.no_permission");
    case model::ErrorCode::NotFound: return simple("error.not_found");
    default: return simple("error.drive");
    }
}

Message whyNotChanged(const model::Error & error)
{
    logError("The look was not changed", error);
    switch (error.code)
    {
    case model::ErrorCode::NotFound: return simple("look.gone");
    case model::ErrorCode::InvalidValue: return simple("look.wrong_name");
    case model::ErrorCode::AccessDenied: return simple("error.no_permission");
    case model::ErrorCode::Unsupported: return simple(core::hasRecycleBin() ? "error.not_recyclable" : "error.no_recycle_bin");
    default: return simple("error.drive");
    }
}
}
