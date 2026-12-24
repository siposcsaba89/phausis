#include "look_commands.h"

#include <string>
#include <utility>
#include "command_support.h"
#include "job_commands.h"
#include "text.h"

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

Value describe(model::SavedLook look)
{
    Value::List cameras;
    for (const std::string & camera : look.cameras)
        cameras.push_back(safeText(camera, MAX_TEXT));
    return Value::Object{
        {"id", safeText(color::toString(look.id), MAX_TEXT)},
        {"label", safeText(look.label, MAX_TEXT)},
        {"cameras", std::move(cameras)},
        {"picture_style", look.picture_style ? Value(safeText(*look.picture_style, MAX_TEXT)) : Value()},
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
    LookPhotos wanted{.with_subfolders = arguments.has("subfolders") && arguments.boolean("subfolders"),
        .camera = arguments.text("camera")};
    if (arguments.has("photos"))
        wanted.photos = arguments.photos("photos");
    if (arguments.has("folder"))
        wanted.folder = arguments.folder("folder");
    if (arguments.has("picture_style"))
        wanted.picture_style = arguments.text("picture_style");
    return wanted;
}

ArgumentInfo optionalPhotos()
{
    ArgumentInfo photos = photosArgument("photos", "Full paths of the photos, instead of a folder");
    photos.required = false;
    return photos;
}
}

Value::Object describeLearnedLook(const LearnedLook & learned)
{
    const model::LookReport & report = learned.report;
    Value::List scenes, skipped, examples;
    for (const model::LookScene & scene : report.scenes)
        scenes.push_back(Value::Object{{"photo", toUtf8(scene.photo.path)}, {"error", orNull(std::optional(scene.error))},
            {"present_error", orNull(scene.present_error)}});
    for (const model::SkippedPhoto & photo : report.skipped)
        skipped.push_back(Value::Object{{"photo", toUtf8(photo.photo.path)}, {"reason", nameOf(photo.reason)}});
    for (const model::PhotoId & photo : report.examples)
        examples.push_back(toUtf8(photo.path));
    return {
        {"state", learned.saved ? "done" : "refused"},
        {"rating", nameOf(report.rating)},
        {"refusal", report.refusal.empty() ? Value() : Value(safeText(report.refusal, MAX_MESSAGE))},
        {"look", learned.saved ? describe(*learned.saved) : Value()},
        {"error", report.scenes.empty() ? Value() : orNull(std::optional(report.error))},
        {"present_error", orNull(report.present_error)},
        {"found", learned.found},
        {"scenes", std::move(scenes)},
        {"skipped", std::move(skipped)},
        {"examples", std::move(examples)},
    };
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
        {"learn_look", "Starts to learn the look of a camera from raw photos and the pictures the camera stored in them, and returns "
            "the job. See job_status for the errors on unseen scenes and the photos that were left out. It needs photos of at least "
            "three different scenes, better five or more, and uses up to 40 photos. The look is saved but not in use, see use_look, unless it is "
            "too bad.",
            {{"camera", "Model of the camera, as in get_photo_info"},
             {"folder", "Full path of a folder with photos", ArgumentType::Folder, false},
             {"subfolders", "Also use the folders inside. Without it false.", ArgumentType::Boolean, false}, optionalPhotos(),
             {"picture_style", "Picture style of the photos, as in get_photo_info. Without it only photos are used whose style is "
                 "not known.", ArgumentType::Text, false}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                answerWithJob(workspace, [&workspace, wanted = wantedPhotos(Arguments(values))] {
                    return startLearningLook(workspace, wanted);
                }, std::move(done));
            }, false, false, true},
    };
}
}
