#include "file_commands.h"

#include <algorithm>
#include <string>
#include <utility>
#include "command_support.h"
#include "core/file_changes.h"
#include "core/folder_changes.h"
#include "core/photo_names.h"
#include "job_commands.h"
#include "text.h"

namespace core
{
namespace
{
Value describeFolders(std::vector<std::filesystem::path> listed)
{
    Value::List folders;
    for (const std::filesystem::path & folder : listed)
        folders.push_back(toUtf8(folder));
    return Value::Object{{"folders", std::move(folders)}};
}

Value describeRenamed(MovedFiles moved)
{
    Value::Object result = describeMoved(moved);
    result.push_back({"group", groupToValue(moved.group)});
    return result;
}

Value describeNames(const std::vector<PlannedName> & plan)
{
    Value::List photos;
    for (const PlannedName & name : plan)
    {
        const bool has_problem = name.problem != NameProblem::None;
        photos.push_back(Value::Object{{"photo", toUtf8(name.photo.path)},
            {"state", has_problem ? "problem" : name.isChange() ? "new_name" : "unchanged"},
            {"name", toUtf8(name.new_photo.path.filename())}, {"has_suffix", name.has_suffix}});
        if (has_problem)
            std::get<Value::Object>(photos.back().data).push_back({"reason", describe(name.problem)});
    }
    return Value::Object{
        {"new_names", std::ranges::count_if(plan, &PlannedName::isChange)},
        {"problems", plan.size() - std::ranges::count(plan, NameProblem::None, &PlannedName::problem)},
        {"photos", std::move(photos)},
    };
}

Value describeFolder(std::filesystem::path folder)
{
    return Value::Object{{"folder", toUtf8(folder)}};
}

Value describePairs(PairedJpegs found)
{
    Value::List sure, doubtful, unread;
    uint64_t sure_size = 0, doubtful_size = 0;
    for (const PairedJpeg & pair : found.pairs)
    {
        Value::Object item{{"jpeg", toUtf8(pair.jpeg)}, {"photo", toUtf8(pair.photo)}, {"size", pair.size}};
        (pair.doubt ? doubtful_size : sure_size) += pair.size;
        if (pair.doubt)
            item.push_back({"reason", describe(*pair.doubt)});
        (pair.doubt ? doubtful : sure).push_back(std::move(item));
    }
    for (const std::filesystem::path & folder : found.unread_folders)
        unread.push_back(toUtf8(folder));
    return Value::Object{
        {"sure_count", sure.size()},
        {"sure_size", sure_size},
        {"doubtful_count", doubtful.size()},
        {"doubtful_size", doubtful_size},
        {"sure", std::move(sure)},
        {"doubtful", std::move(doubtful)},
        {"unread_folders", std::move(unread)},
    };
}

std::vector<ArgumentInfo> renameArguments()
{
    return {manyPhotos(),
        {"date", "Start with the day the photo was taken, as 2020-08-01. Without it true.", ArgumentType::Boolean, false},
        {"place", "A place or another text for all photos", ArgumentType::Text, false},
        {"number", "The last part: the last digits of the present name, a new counter in the order of the photos, or nothing. "
            "Without it original.", ArgumentType::Text, false, {}, {}, {"original", "counter", "none"}},
        {"first_number", "Of the counter, 1 without it", ArgumentType::Integer, false, 0.0, 999999999.0}};
}

void planRenaming(Workspace & workspace, const Value::Object & values, CallDone done,
    std::function<model::Result<Value>(const std::vector<PlannedName> &)> use)
{
    const Arguments arguments(values);
    NamePattern pattern;
    if (arguments.has("date"))
        pattern.has_date = arguments.boolean("date");
    if (arguments.has("place"))
        pattern.place = arguments.text("place");
    if (arguments.has("number"))
        pattern.number = arguments.text("number") == "counter" ? NumberPart::Counter :
            arguments.text("number") == "none" ? NumberPart::None : NumberPart::Original;
    if (arguments.has("first_number"))
        pattern.first_number = arguments.integer("first_number");
    std::vector<PhotoToName> photos;
    for (model::PhotoId & photo : arguments.photos("photos"))
        photos.push_back({std::move(photo)});
    readNameFacts(workspace, std::move(photos), pattern.has_date, nullptr, nullptr,
        [pattern, use = std::move(use), done = std::move(done)](const model::Result<NameFacts> & facts) {
            if (done)
                done(facts.and_then([&](const NameFacts & known) { return planNames(known, pattern); }).and_then(use)
                    .transform_error(safeError));
        });
}
}

std::vector<CommandInfo> fileCommands()
{
    return {
        {"move_photos", "Starts to move photos to another folder and returns the job. See job_status. The saved edit, .xmp files and "
            "the JPEG of the camera, also one in the subfolder JPEG, go with a photo. Nothing is replaced: a photo stays when one "
            "of its files exists there already. To another drive, also from a memory card, the files are copied, read back and "
            "compared, and then the originals are deleted for good, not to the recycle bin. When the originals cannot be deleted, "
            "the state of the photo is \"copied\" and they are in \"left\". It cannot be undone.",
            {manyPhotos(), {"folder", "Full path of an existing folder", ArgumentType::Folder}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                answerWithJob(workspace, [&workspace, photos = arguments.photos("photos"), folder = arguments.folder("folder")] {
                    return startMoving(workspace, photos, folder);
                }, std::move(done));
            }, false, true, true},
        {"rename_photo", "Gives a photo another name in its folder, together with its saved edit, .xmp files and the JPEG of the "
            "camera, also one in the subfolder JPEG. Nothing is replaced. undo_group takes it back with the group of the result.",
            {onePhoto(), {"name", "New name without the extension"}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                renamePhoto(workspace, arguments.photo("photo"), arguments.text("name"),
                    withValue(std::move(done), describeRenamed));
            }, false, true},
        {"preview_rename_photos", "The names rename_photos would give, without changing anything. The state of a photo is new_name, "
            "unchanged, or problem with a reason. A name that is taken gets a number, such as \" (2)\".", renameArguments(),
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                planRenaming(workspace, values, std::move(done), describeNames);
            }, true},
        {"rename_photos", "Starts to rename many photos by one pattern, such as 2020-08-01_Place_7784, and returns the job. See "
            "job_status, and preview_rename_photos for the names. The files of a photo go with it, as with rename_photo. Nothing is "
            "replaced: a name that is taken gets a number, such as \" (2)\". A photo without a capture time or number that the "
            "pattern needs keeps its name. undo_group takes everything back.", renameArguments(),
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                planRenaming(workspace, values, std::move(done), [&workspace](const std::vector<PlannedName> & plan) {
                    return startRenaming(workspace, plan).transform([&](uint64_t job) {
                        return describeJob(*workspace.jobs().find(job));
                    });
                });
            }, false, false, true},
        {"recycle_photos", "Starts to move photos to the recycle bin and returns the job. See job_status. The saved edit, .xmp "
            "files and the JPEG of the camera, also one in the subfolder JPEG, go with a photo. A photo that the recycle bin would not keep stays.",
            {manyPhotos()},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                answerWithJob(workspace, [&workspace, photos = Arguments(values).photos("photos")] {
                    return startRecycling(workspace, photos);
                }, std::move(done));
            }, false, true, true, true},
        {"list_paired_jpegs", "JPEG files with the same name as a raw photo beside them, with their size in bytes. The sure ones "
            "were written by the camera together with the photo, the doubtful ones have a reason.",
            {{"folder", "Full path of the folder", ArgumentType::Folder},
             {"subfolders", "Also look into the folders inside. Without it false.", ArgumentType::Boolean, false}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                listPairedJpegs(workspace, arguments.folder("folder"),
                    arguments.has("subfolders") && arguments.boolean("subfolders"), withValue(std::move(done), describePairs));
            }, true},
        {"move_paired_jpegs", "Starts to move JPEG files of the camera to a folder beside them and returns the job. See "
            "job_status. Each one is checked again, and doubtful ones stay.",
            {photosArgument("jpegs", "Full paths of the sure files from list_paired_jpegs"),
             {"subfolder", "Name of the folder, JPEG without it. It is made when it is missing.", ArgumentType::Text, false}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                std::vector<std::filesystem::path> jpegs;
                for (model::PhotoId & jpeg : arguments.photos("jpegs"))
                    jpegs.push_back(std::move(jpeg.path));
                answerWithJob(workspace, [&workspace, jpegs, name = arguments.has("subfolder") ? arguments.text("subfolder") : "JPEG"] {
                    return startMovingJpegs(workspace, jpegs, name);
                }, std::move(done));
            }, false, true, true},
        {"list_folders", "The folders directly in a folder, sorted by name. Links to other places are left out.",
            {{"folder", "Full path of the folder", ArgumentType::Folder}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                listFolders(workspace, Arguments(values).folder("folder"),
                    withValue<std::vector<std::filesystem::path>>(std::move(done), describeFolders));
            }, true},
        {"create_folder", "Makes a new folder in an existing one and returns its path. It fails when the name exists already.",
            {{"folder", "Full path of the existing folder", ArgumentType::Folder}, {"name", "Name of the new folder"}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const Arguments arguments(values);
                createFolder(workspace, arguments.folder("folder"), arguments.text("name"),
                    withValue<std::filesystem::path>(std::move(done), describeFolder));
            }},
        {"delete_empty_folder", "Removes a folder only when nothing is in it. A folder with content stays, also when the content "
            "is a hidden file such as desktop.ini or Thumbs.db.",
            {{"folder", "Full path of the folder", ArgumentType::Folder}},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                const std::filesystem::path folder = Arguments(values).folder("folder");
                deleteEmptyFolder(workspace, folder, [folder, done = withValue<std::filesystem::path>(std::move(done),
                    describeFolder)](const model::Result<void> & result) { done(result.transform([&] { return folder; })); });
            }, false, true},
    };
}
}
