#include "import_commands.h"

#include <algorithm>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include "command_support.h"
#include "core/import_list.h"
#include "core/import_places.h"
#include "core/photo_filter.h"
#include "core/photo_import.h"
#include "file_names.h"
#include "import_previews.h"
#include "job_commands.h"
#include "text.h"
#include <model/append.h>

namespace fs = std::filesystem;

namespace core
{
namespace
{
const size_t MOST_CHARACTERS = 200;
const size_t MOST_PREVIEWS = 20;

std::unexpected<model::Error> invalid(std::string message)
{
    return std::unexpected(model::Error{model::ErrorCode::InvalidValue, std::move(message)});
}

ArgumentInfo sourceArgument()
{
    return {"source", "Where the new photos are, with everything inside: camera for the only camera on the cable, camera:NAME for one "
        "from list_import_sources, or the full path of a memory card or folder", ArgumentType::Source};
}

ArgumentInfo targetArgument()
{
    return {"folder", "Full path of the existing folder with all photos of the user, not the one of a day", ArgumentType::Folder};
}

ArgumentInfo formatArgument()
{
    return {"folder_format", std::format("Folder of a day inside, from {{year}}, {{month}} and {{day}}. Without it {}, such as {}.",
        DEFAULT_FOLDER_FORMAT, exampleOf(DEFAULT_FOLDER_FORMAT).value()), ArgumentType::Text, false};
}

ArgumentInfo choiceArgument()
{
    return {"copy", "Which file when there is a raw file and a JPEG of a photo. The other one stays on the source and new. A photo "
        "with only one file is always copied. Without it both.", ArgumentType::Text, false, {}, {}, {"both", "raw", "jpeg"}};
}

ArgumentInfo listArgument(std::string name, std::string description)
{
    ArgumentInfo result{std::move(name), std::move(description), ArgumentType::List, false};
    result.min_items = 1;
    result.content = {ArgumentInfo{}};
    return result;
}

ArgumentInfo daysArgument(std::string description = "Only these days, such as 2020-08-01. Without it all days.")
{
    return listArgument("days", std::move(description));
}

ArgumentInfo onlyArgument()
{
    return listArgument("photos", "Only these photos, as full paths of files from list_new_photos. One file of a photo stands for "
        "both, the raw file and its JPEG. With days only those of them that are from these days.");
}

ArgumentInfo previewedArgument()
{
    ArgumentInfo result = listArgument("photos", "Full paths of files from list_new_photos, raw files or JPEGs");
    result.required = true;
    result.max_items = MOST_PREVIEWS;
    return result;
}

ArgumentInfo leaveOutArgument()
{
    return listArgument("leave_out", "Not these photos, written as for photos");
}

ArgumentInfo videosArgument(std::string description)
{
    return {"videos", std::move(description), ArgumentType::Boolean, false};
}

bool isTrue(const Arguments & arguments, std::string_view name)
{
    return arguments.has(name) && arguments.boolean(name);
}

ImportTarget targetOf(const Arguments & arguments)
{
    ImportTarget target{arguments.folder("folder")};
    if (arguments.has("folder_format"))
        target.format = arguments.text("folder_format");
    return target;
}

PairChoice choiceOf(const Arguments & arguments)
{
    const std::string choice = arguments.has("copy") ? arguments.text("copy") : "both";
    return choice == "raw" ? PairChoice::Raw : choice == "jpeg" ? PairChoice::Jpeg : PairChoice::Both;
}

model::Result<std::optional<ImportDays>> daysOf(const Value::Object & values)
{
    if (!find(values, "days"))
        return std::nullopt;
    ImportDays days;
    for (const Value & item : std::get<Value::List>(find(values, "days")->data))
    {
        const auto day = parseDay(std::get<std::string>(item.data));
        if (!day)
            return invalid("days must be written as 2020-08-01");
        days.insert(*day);
    }
    return days;
}

model::Result<std::optional<std::set<size_t>>> photosOf(const Value::Object & values, std::string_view argument, const ImportList & list)
{
    const Value * paths = find(values, argument);
    if (!paths)
        return std::nullopt;
    std::map<fs::path::string_type, size_t> known;
    for (const ListedImport & file : list.files)
        known.emplace(nameKey(file.file.path.lexically_normal()), file.photo);
    std::set<size_t> photos;
    for (const Value & item : std::get<Value::List>(paths->data))
    {
        const std::string & text = std::get<std::string>(item.data);
        const auto photo = known.find(nameKey(fs::path(std::u8string(text.begin(), text.end())).lexically_normal()));
        if (photo == known.end())
            return std::unexpected(model::Error{model::ErrorCode::NotFound, std::format("{} has a file that is not on the source: {}",
                argument, safeText(text, MOST_CHARACTERS))});
        photos.insert(photo->second);
    }
    return photos;
}

model::Result<ImportSelection> withPhotos(ImportSelection selection, const Value::Object & values, const ImportList & list)
{
    auto photos = photosOf(values, "photos", list), left_out = photosOf(values, "leave_out", list);
    if (!photos || !left_out)
        return std::unexpected(photos ? left_out.error() : photos.error());
    selection.photos = std::move(*photos);
    selection.left_out = std::move(*left_out).value_or(std::set<size_t>());
    return selection;
}

/// An error that arrives as from every other command.
void answerWithError(Workspace & workspace, model::Error error, CallDone done)
{
    answerWithJob(workspace, [error = std::move(error)]() -> model::Result<uint64_t> { return std::unexpected(error); }, std::move(done));
}

model::Result<ImportPlace> findCamera(const std::vector<ImportPlace> & places, std::string_view name)
{
    std::vector<ImportPlace> cameras;
    std::string names;
    for (const ImportPlace & place : places)
        if (!place.camera.empty())
        {
            cameras.push_back(place);
            names += (names.empty() ? "" : ", ") + place.name;
        }
    if (cameras.empty())
        return std::unexpected(model::Error{model::ErrorCode::NotFound, "no camera is connected. It must be switched on. On the cable, Wi-Fi in "
            "the camera must be off. Over Wi-Fi, which works on Windows with a Canon camera, it must be on the network of this computer "
            "with its function \"Remote control (EOS Utility)\""});
    if (name.empty() && cameras.size() == 1)
        return cameras.front();
    const auto camera = std::ranges::find(cameras, name, &ImportPlace::name);
    if (camera == cameras.end())
        return std::unexpected(model::Error{model::ErrorCode::NotFound, std::format("{}, connected: {}",
            name.empty() ? "there are several cameras" : "there is no such camera", names)});
    return *camera;
}

void openSource(Workspace & workspace, const Value::Object & values,
    std::function<void(const model::Result<std::shared_ptr<ImportSource>> &)> done)
{
    const Arguments arguments(values);
    const std::string & text = arguments.text("source");
    if (!isCameraSource(text))
        return done(openFolderSource(workspace.services().disk, workspace.services().source, arguments.folder("source")));
    const std::string name = text.substr(std::min(text.size(), CAMERA_SOURCE.size() + 1));
    listPlaces(workspace, [&workspace, name, done](const model::Result<std::vector<ImportPlace>> & places) {
        done(places.and_then([&](const auto & found) { return findCamera(found, name); })
            .transform([&](const ImportPlace & camera) { return openPlace(workspace.services(), camera); }));
    });
}

using SourceDone = std::function<void(std::shared_ptr<ImportSource>, const model::Result<ImportList> &)>;

void readSource(Workspace & workspace, const Value::Object & values, ImportTarget target, SourceDone done)
{
    openSource(workspace, values, [&workspace, target = std::move(target), done = std::move(done)](
        const model::Result<std::shared_ptr<ImportSource>> & source) {
        if (!source)
            return done(nullptr, std::unexpected(source.error()));
        listImport(workspace, *source, target, nullptr, nullptr,
            [source = *source, done](const model::Result<ImportList> & list) { done(source, list); });
    });
}

Value dayToValue(const std::optional<std::chrono::year_month_day> & day)
{
    return day ? Value(std::format("{:%Y-%m-%d}", *day)) : Value();
}

void addAmounts(Value::Object & object, const NewFiles & files, const FileAmount & known, PairChoice choice)
{
    const FileAmount chosen = files.chosen(choice), left = files.left(choice);
    model::append(object, Value::Object{{"new", chosen.files}, {"new_size", chosen.bytes}, {"known", known.files},
        {"other_file_of_pair", left.files}});
}

void addVideos(Value::Object & object, const FileAmount & videos, const FileAmount & known)
{
    model::append(object, Value::Object{{"videos", videos.files}, {"videos_size", videos.bytes}, {"known_videos", known.files}});
}

Value describePhoto(const ImportList & list, const SourcePhoto & photo)
{
    Value::List files;
    for (const size_t i : photo.files)
        files.push_back(Value::Object{{"file", toUtf8(list.files[i].file.path)}, {"size", list.files[i].file.size},
            {"known", list.files[i].isKnown()}});
    const auto & time = list.files[photo.files.front()].file.time;
    return Value::Object{{"time", time ? Value(std::format("{:%Y-%m-%dT%H:%M:%S}", *time)) : Value()}, {"files", std::move(files)}};
}

struct ListOptions
{
    PairChoice choice = PairChoice::Both;
    std::optional<ImportDays> days;
    bool with_files = false;
    bool with_photos = false;
};

Value describeList(const ImportList & list, const ListOptions & options)
{
    const PairChoice choice = options.choice;
    Value::List days, unread;
    const auto photos = options.with_photos ? photosByDay(list) : decltype(photosByDay(list))();
    for (const ImportDay & day : list.counts.days)
    {
        if (options.days && (!day.day || !options.days->contains(*day.day)))
            continue;
        Value::Object item{{"day", dayToValue(day.day)}, {"folder", day.folder.empty() ? Value() : Value(toUtf8(day.folder))}};
        addAmounts(item, day.new_files, day.known, choice);
        addVideos(item, day.videos, day.known_videos);
        if (options.with_files)
        {
            Value::List names;
            for (const ListedImport & file : list.files)
                if (file.day == day.day && !file.isKnown())
                    names.push_back(toUtf8(file.file.path));
            item.push_back({"new_files", std::move(names)});
        }
        if (options.with_photos)
        {
            Value::List described;
            for (const SourcePhoto & photo : photos.at(day.day))
                described.push_back(describePhoto(list, photo));
            item.push_back({"photos", std::move(described)});
        }
        days.push_back(std::move(item));
    }
    for (const fs::path & folder : list.counts.unread_folders)
        unread.push_back(toUtf8(folder));
    Value::Object result;
    addAmounts(result, list.counts.newFiles(), list.counts.known(), choice);
    addVideos(result, list.counts.videos, list.counts.known_videos);
    model::append(result, Value::Object{{"others", list.counts.others.files}, {"remembered", list.counts.remembered},
        {"unread_folders", std::move(unread)}, {"days", std::move(days)}});
    return result;
}

void listNewPhotos(Workspace & workspace, const Value::Object & values, Origin, CallDone done)
{
    const Arguments arguments(values);
    auto days = daysOf(values);
    if (!days)
        return answerWithError(workspace, days.error(), std::move(done));
    readSource(workspace, values, targetOf(arguments), [options = ListOptions{choiceOf(arguments), std::move(*days),
        isTrue(arguments, "files"), isTrue(arguments, "photos")}, done = std::move(done)](const std::shared_ptr<ImportSource> &,
        const model::Result<ImportList> & list) {
        if (done)
            done(list.transform([&](const ImportList & found) { return describeList(found, options); })
                .transform_error(safeError));
    });
}

Value describePreviews(const std::vector<ImportPreview> & previews)
{
    Value::List pictures;
    for (const auto & [file, jpeg] : previews)
    {
        Value::Object picture{{"file", toUtf8(file)}, {"state", jpeg ? "done" : "failed"}};
        if (jpeg)
            model::append(picture, Value::Object{{"width", jpeg->size.width}, {"height", jpeg->size.height},
                {"mime_type", "image/jpeg"}, {"image", jpeg->data}});
        else
            picture.push_back({"error", safeError(jpeg.error()).message});
        pictures.push_back(std::move(picture));
    }
    return Value::Object{{"pictures", std::move(pictures)}};
}

void previewNewPhotos(Workspace & workspace, const Value::Object & values, Origin, CallDone done)
{
    if (!workspace.services().disk || !workspace.services().writer)
        return answerWithError(workspace, {model::ErrorCode::Unsupported, "this program cannot make previews"}, std::move(done));
    std::vector<fs::path> files;
    for (const Value & item : std::get<Value::List>(find(values, "photos")->data))
    {
        const std::string & text = std::get<std::string>(item.data);
        files.emplace_back(std::u8string(text.begin(), text.end()));
    }
    openSource(workspace, values, [&workspace, files = std::move(files), done = std::move(done)](
        const model::Result<std::shared_ptr<ImportSource>> & source) {
        const auto answer = [done](const model::Result<std::vector<ImportPreview>> & previews) {
            if (done)
                done(previews.transform(describePreviews).transform_error(safeError));
        };
        if (!source)
            return answer(std::unexpected(source.error()));
        readImportPreviews(workspace, *source, files, answer);
    });
}

void importPhotos(Workspace & workspace, const Value::Object & values, Origin, CallDone done)
{
    const Arguments arguments(values);
    auto days = daysOf(values);
    if (!days)
        return answerWithError(workspace, days.error(), std::move(done));
    const ImportSelection selection{.days = std::move(*days), .choice = choiceOf(arguments), .videos = isTrue(arguments, "videos"),
        .again = isTrue(arguments, "again")};
    const ImportOptions options{targetOf(arguments), isTrue(arguments, "jpegs_in_subfolder")};
    readSource(workspace, values, options.target, [&workspace, selection, values, options, done = std::move(done)](
        const std::shared_ptr<ImportSource> & source, const model::Result<ImportList> & list) {
            const auto chosen = list.and_then([&](const ImportList & found) { return withPhotos(selection, values, found); });
            if (!chosen)
                return done ? done(std::unexpected(safeError(chosen.error()))) : void();
            startImport(workspace, source, choosePhotos(*list, *chosen), options,
                [&workspace, done](const model::Result<uint64_t> & job) {
                    if (done)
                        done(job.transform([&](uint64_t number) { return describeJob(*workspace.jobs().find(number)); })
                            .transform_error(safeError));
                });
        });
}

void markDaysImported(Workspace & workspace, const Value::Object & values, Origin, CallDone done)
{
    const Arguments arguments(values);
    const bool imported = !arguments.has("imported") || arguments.boolean("imported");
    auto days = daysOf(values);
    if (!days)
        return answerWithError(workspace, days.error(), std::move(done));
    if (!*days && !arguments.has("photos"))
        return answerWithError(workspace, {model::ErrorCode::InvalidValue, "days or photos must be given"}, std::move(done));
    const ImportSelection selection{.days = std::move(*days), .videos = isTrue(arguments, "videos")};
    readSource(workspace, values, {}, [&workspace, imported, selection, values, done = std::move(done)](
        const std::shared_ptr<ImportSource> &, const model::Result<ImportList> & list) {
        const auto chosen = list.and_then([&](const ImportList & found) { return withPhotos(selection, values, found); });
        if (!chosen)
            return done ? done(std::unexpected(safeError(chosen.error()))) : void();
        markPhotos(workspace, *list, *chosen, imported, [imported, done](const model::Result<size_t> & count) {
            if (done)
                done(count.transform([&](size_t files) { return Value(Value::Object{{"imported", imported}, {"files", files}}); })
                    .transform_error(safeError));
        });
    });
}

void listImportSources(Workspace & workspace, const Value::Object &, Origin, CallDone done)
{
    listPlaces(workspace, [done = std::move(done)](const model::Result<std::vector<ImportPlace>> & places) {
        if (!done)
            return;
        done(places.transform([](const std::vector<ImportPlace> & found) {
            Value::List sources;
            for (const ImportPlace & place : found)
            {
                const bool is_camera = !place.camera.empty();
                sources.push_back(Value::Object{{"kind", is_camera ? "camera" : "card"}, {"name", safeText(place.name, MOST_CHARACTERS)},
                    {"source", is_camera ? std::format("{}:{}", CAMERA_SOURCE, place.name) : toUtf8(place.folder)}});
            }
            return Value(Value::Object{{"sources", std::move(sources)}});
        }).transform_error(safeError));
    });
}

void readCollection(Workspace & workspace, const Value::Object & values, Origin, CallDone done)
{
    answerWithJob(workspace, [&workspace, folder = Arguments(values).folder("folder")] {
        return startReadingCollection(workspace, folder);
    }, std::move(done));
}
}

bool isCameraSource(std::string_view text)
{
    return text == CAMERA_SOURCE || (text.starts_with(CAMERA_SOURCE) && text[CAMERA_SOURCE.size()] == ':');
}

std::vector<CommandInfo> importCommands()
{
    return {
        {"list_import_sources", "The cameras on the USB cable, the memory cards, and on Windows the Canon cameras on the network that are "
            "connected now. The source is the value for the other commands. It asks nothing of a camera. A camera on the cable is only "
            "seen when it is switched on and its Wi-Fi is off.",
            {}, listImportSources, true},
        {"list_new_photos", "The photos on a camera, a memory card or in a folder that were not imported yet, as numbers of files "
            "and bytes for each day. Known files were imported, are in the folder of their day, or were marked. Other files are only "
            "counted, because import_photos never copies them, and videos only when it is told to: before the user formats a card, tell "
            "them about these, about other_file_of_pair and about unread_folders. The first list from a camera takes some seconds. "
            "When remembered is 0, nothing was imported yet, and read_collection should come first if the user has photos already.",
            {sourceArgument(), targetArgument(), formatArgument(), choiceArgument(),
             {"files", "Also the full path of every new file. Without it false.", ArgumentType::Boolean, false},
             {"photos", "Also every photo, new or known, with the time when it was taken and its files: a raw file, a JPEG or both. "
              "Without it false.", ArgumentType::Boolean, false},
             daysArgument("Describe only these days, such as 2020-08-01. The sums are still those of all days.")},
            listNewPhotos, true},
        {"preview_new_photos", "Small pictures of photos that are still on a camera, a memory card or in a folder, to choose what to import. "
            "They are the ones the camera has stored, often 160 pixels wide, so they show the subject but not the sharpness. A file "
            "without one has the state failed and an error. From the camera an upright photo can lie on its side. Nothing on the source "
            "is changed.", {sourceArgument(), previewedArgument()}, previewNewPhotos, true},
        {"import_photos", "Starts to copy the new photos from a camera, memory card or folder to the folders of their days and returns the job, "
            "with one item for each file. See job_status, and list_new_photos for what is new. Nothing on the source is changed or "
            "deleted, and nothing is replaced: a name that is taken by another photo gets a number, such as \" (2)\". Every copy is read "
            "back and compared before it counts as imported. An existing folder with more behind the date, such as 2020_08_01 Balaton, "
            "is used. was_there means that the same file was in the folder already. There is no undo.",
            {sourceArgument(), targetArgument(), daysArgument(), onlyArgument(), leaveOutArgument(), formatArgument(), choiceArgument(),
             videosArgument("Also copy videos, to the same folders. Without it false."),
             {"jpegs_in_subfolder", "Put the JPEG of a raw file into the subfolder JPEG or jpg of the day. Without it false.",
              ArgumentType::Boolean, false},
             {"again", "Also copy photos that were imported before, for example when they were deleted by mistake. Without it false.",
              ArgumentType::Boolean, false}},
            importPhotos, false, false, true},
        {"read_collection", "Starts to remember all photos and videos in a folder and the folders inside as imported, and returns the job. For the "
            "first use, so that photos the user has already are not new. It only reads the photos. Doing it again is harmless.",
            {{"folder", "Full path of the folder", ArgumentType::Folder}}, readCollection, false, false, true},
        {"mark_days_imported", "Makes the photos that a camera, memory card or folder has now from the given days, or the given photos, count as imported without copying "
            "them, for example because the user has deleted these photos. Only do it when the user asks for it. With imported false the "
            "marks go away again, but not those of photos that were really imported.",
            {sourceArgument(), daysArgument("Days such as 2020-08-01. Without them photos is needed."), onlyArgument(), leaveOutArgument(),
             videosArgument("Also the videos of these days. Without it false."),
             {"imported", "False takes the marks away. Without it true.", ArgumentType::Boolean, false}},
            markDaysImported},
    };
}
}
