#include "look_commands.h"

#include <string>
#include <utility>
#include "command_support.h"
#include "job_commands.h"
#include "text.h"
#include <model/append.h>

namespace core
{
namespace
{
std::string_view nameOf(model::SkipReason reason)
{
    switch (reason)
    {
    case model::SkipReason::Unreadable: return "unreadable";
    case model::SkipReason::OtherCamera: return "other_camera";
    case model::SkipReason::OtherStyle: return "other_style";
    case model::SkipReason::SmallPreview: return "small_preview";
    case model::SkipReason::OtherShape: return "other_shape";
    case model::SkipReason::NoMatch: return "no_match";
    case model::SkipReason::FewSamples: return "few_samples";
    case model::SkipReason::SameScene: return "same_scene";
    case model::SkipReason::Extreme: return "extreme";
    case model::SkipReason::ConvertedFile: return "converted_file";
    case model::SkipReason::Monochrome: return "monochrome";
    case model::SkipReason::CreativeFilter: return "creative_filter";
    case model::SkipReason::UnknownColours: return "unknown_colours";
    case model::SkipReason::OtherSensor: return "other_sensor";
    }
    std::unreachable();
}

std::string_view nameOf(model::LookGap gap)
{
    switch (gap)
    {
    case model::LookGap::BrightOutdoor: return "bright_outdoor";
    case model::LookGap::OtherLight: return "other_light";
    case model::LookGap::BlueSky: return "blue_sky";
    case model::LookGap::GreenPlants: return "green_plants";
    case model::LookGap::RedOrOrange: return "red_or_orange";
    case model::LookGap::Skin: return "skin";
    case model::LookGap::BrightAreas: return "bright_areas";
    case model::LookGap::DarkAreas: return "dark_areas";
    }
    std::unreachable();
}

std::string_view nameOf(model::LookRating rating)
{
    switch (rating)
    {
    case model::LookRating::Good: return "good";
    case model::LookRating::Provisional: return "provisional";
    case model::LookRating::Refused: return "refused";
    }
    std::unreachable();
}

template <typename T>
Value orNull(const std::optional<T> & value)
{
    return value ? Value(*value) : Value();
}

Value orNull(const std::optional<model::LookError> & error)
{
    return error ? Value(Value::Object{{"mean", error->mean}, {"percentile_95", error->percentile_95}}) : Value();
}

Value describeNames(const std::vector<std::string> & names)
{
    Value::List result;
    for (const std::string & name : names)
        result.push_back(safeText(name, MAX_TEXT));
    return result;
}

Value describeStyle(const std::optional<std::string> & style)
{
    return style ? Value(safeText(*style, MAX_TEXT)) : Value();
}

Value describePhotos(const std::vector<model::PhotoId> & photos)
{
    Value::List result;
    for (const model::PhotoId & photo : photos)
        result.push_back(toUtf8(photo.path));
    return result;
}

Value describeSkipped(const std::vector<model::SkippedPhoto> & photos)
{
    Value::List result;
    for (const model::SkippedPhoto & skipped : photos)
        result.push_back(Value::Object{{"photo", toUtf8(skipped.photo.path)}, {"reason", nameOf(skipped.reason)}});
    return result;
}

Value describeGroup(const model::LookGroup & group)
{
    Value::List missing;
    for (const model::LookGap gap : group.missing)
        missing.push_back(nameOf(gap));
    return Value::Object{{"cameras", describeNames(group.cameras)}, {"picture_style", describeStyle(group.picture_style)},
        {"photo_count", group.photo_count}, {"chosen", describePhotos(group.chosen)},
        {"may_have_tone_options", group.may_have_tone_options}, {"missing", std::move(missing)}};
}

Value describe(model::SavedLook look)
{
    return Value::Object{
        {"id", safeText(color::toString(look.id), MAX_TEXT)},
        {"label", safeText(look.label, MAX_TEXT)},
        {"cameras", describeNames(look.cameras)},
        {"picture_style", describeStyle(look.picture_style)},
        {"provisional", look.is_provisional},
        {"own", look.is_own},
        {"in_use", look.is_in_use},
        {"scenes", orNull(look.scenes)},
        {"error", orNull(look.error)},
    };
}

Value describe(model::SavedLooks list)
{
    Value::List looks, unreadable;
    for (model::SavedLook & look : list.looks)
        looks.push_back(describe(std::move(look)));
    for (const std::string & problem : list.problems)
        unreadable.push_back(safeText(problem, MAX_MESSAGE));
    return Value::Object{{"looks", std::move(looks)}, {"unreadable", std::move(unreadable)}};
}

Value describe(std::filesystem::path file)
{
    return Value::Object{{"file", toUtf8(file)}};
}

LookDone<void> withId(CallDone done, std::string id)
{
    return [done = std::move(done), id = std::move(id)](const model::Result<void> & result) {
        if (done)
            done(result.transform([&] { return Value(Value::Object{{"id", id}}); }).transform_error(safeError));
    };
}

ArgumentInfo idArgument()
{
    return {"id", "The id of a look from list_looks"};
}

color::ProfileId idOf(const Arguments & arguments)
{
    return color::parseProfileId(arguments.text("id")).value_or(color::ProfileId{arguments.text("id")});
}

LookPhotos wantedPhotos(const Arguments & arguments)
{
    LookPhotos wanted{.with_subfolders = arguments.has("subfolders") && arguments.boolean("subfolders")};
    if (arguments.has("photos"))
        wanted.photos = arguments.photos("photos");
    if (arguments.has("folder"))
        wanted.folder = arguments.folder("folder");
    return wanted;
}

std::optional<std::string> optionalText(const Arguments & arguments, std::string_view name)
{
    return arguments.has(name) ? std::optional(arguments.text(name)) : std::nullopt;
}

std::vector<ArgumentInfo> withPhotoArguments(std::vector<ArgumentInfo> others)
{
    ArgumentInfo photos = photosArgument("photos", "Full paths of the photos, instead of a folder");
    photos.required = false;
    std::vector<ArgumentInfo> result{{"folder", "Full path of a folder with photos", ArgumentType::Folder, false},
        {"subfolders", "Also use the folders inside. Without it false.", ArgumentType::Boolean, false}, std::move(photos)};
    model::append(result, std::move(others));
    return result;
}
}

Value::Object describeLearnedLook(const LearnedLook & learned)
{
    const model::LookReport & report = learned.report;
    Value::List scenes;
    for (const model::LookScene & scene : report.scenes)
        scenes.push_back(Value::Object{{"photo", toUtf8(scene.photo.path)}, {"error", orNull(std::optional(scene.error))},
            {"present_error", orNull(scene.present_error)}});
    return {
        {"state", learned.saved ? "done" : "refused"},
        {"rating", nameOf(report.rating)},
        {"refusal", report.refusal.empty() ? Value() : Value(safeText(report.refusal, MAX_MESSAGE))},
        {"look", learned.saved ? describe(*learned.saved) : Value()},
        {"error", report.scenes.empty() ? Value() : orNull(std::optional(report.error))},
        {"present_error", orNull(report.present_error)},
        {"found", learned.found},
        {"group", learned.group ? describeGroup(*learned.group) : Value()},
        {"scenes", std::move(scenes)},
        {"skipped", describeSkipped(report.skipped)},
        {"examples", describePhotos(report.examples)},
    };
}

Value::Object describeLookPhotos(const CheckedLookPhotos & checked)
{
    Value::List groups;
    for (const model::LookGroup & group : checked.survey.groups)
        groups.push_back(describeGroup(group));
    return {{"state", "done"}, {"found", checked.found}, {"groups", std::move(groups)}, {"suggested", orNull(checked.survey.suggested)},
        {"skipped", describeSkipped(checked.survey.skipped)}};
}

std::vector<CommandInfo> lookCommands()
{
    return {
        {"list_looks", "The looks, which give photos the colours of the pictures their camera makes. own is true for those of the "
            "user, and the others belong to PixelLight. Unedited photos of its cameras in its picture_style start with a look that is "
            "in_use. error is the colour difference to the camera on scenes the look had not seen, good up to 3. A file that cannot "
            "be read is in unreadable.", {},
            [](Workspace & workspace, const Value::Object &, Origin, CallDone done) {
                listLooks(workspace, withValue<model::SavedLooks>(std::move(done), describe));
            }, true},
        {"use_look", "Unedited photos of the cameras of this look in its picture style start with it from now on, or no longer. "
            "Edited photos stay as they are. A look of PixelLight comes back into use in place of one of the user.",
            {idArgument(), {"use", "False takes a look of the user out of use. Without it true.", ArgumentType::Boolean, false}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                useLook(workspace, idOf(arguments), !arguments.has("use") || arguments.boolean("use"),
                    withId(std::move(done), arguments.text("id")));
            }},
        {"rename_look", "Gives a look of the user another label. Its id stays, so photos keep it.",
            {idArgument(), {"label", "New label, up to 100 characters"}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                renameLook(workspace, idOf(arguments), arguments.text("label"), withId(std::move(done), arguments.text("id")));
            }},
        {"delete_look", "Moves the file of a look of the user to the recycle bin. Photos that were edited with it show the standard "
            "look and a warning until the file is back.", {idArgument()},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                deleteLook(workspace, idOf(arguments), withId(std::move(done), arguments.text("id")));
            }, false, true},
        {"import_look", "Copies a look from a file, such as one from export_look of another user. It is not in use before use_look.",
            {photoArgument("file", "Full path of the JSON file")},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                importLook(workspace, Arguments(values).photo("file").path, withValue<model::SavedLook>(std::move(done), describe));
            }},
        {"export_look", "Writes a look of the user as a new file for other people. It has the names of the camera and numbers, and "
            "nothing about the photos or the user.",
            {idArgument(), {"folder", "Full path of an existing folder", ArgumentType::Folder}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                exportLook(workspace, idOf(arguments), arguments.folder("folder"),
                    withValue<std::filesystem::path>(std::move(done), describe));
            }},
        {"check_look_photos", "Starts to find out which looks can be learned from raw photos, and returns the job. See job_status. Each "
            "group holds photos of one camera in one picture style, with the photos chosen for learn_look and what is missing in them. "
            "suggested is the place of the best group, counted from 0. Nothing is changed.", withPhotoArguments({}),
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                answerWithJob(workspace, [&workspace, wanted = wantedPhotos(Arguments(values))] {
                    return startCheckingLookPhotos(workspace, wanted);
                }, std::move(done));
            }, true, false, true},
        {"learn_look", "Starts to learn the look of a camera from raw photos and the pictures the camera stored in them, and returns "
            "the job. See job_status for the errors on unseen scenes and the photos that were left out. It needs photos of at least "
            "three different scenes, better five or more, and chooses up to 40. The look is saved but not in use, see use_look, "
            "unless it is too bad.",
            withPhotoArguments({{"camera", "Model of the camera. Without it the one with the most suitable photos.", ArgumentType::Text, false},
                {"picture_style", "Picture style of the photos, or unknown for photos that do not tell it. Without it the most used "
                    "one with enough photos.", ArgumentType::Text, false}}),
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                answerWithJob(workspace, [&workspace, wanted = wantedPhotos(arguments),
                    wish = LookWish{optionalText(arguments, "camera"), optionalText(arguments, "picture_style")}] {
                    return startLearningLook(workspace, wanted, wish);
                }, std::move(done));
            }, false, false, true},
    };
}
}
