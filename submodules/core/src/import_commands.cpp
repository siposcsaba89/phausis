#include "import_commands.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include "arguments.h"
#include "core/import_list.h"
#include "core/import_places.h"
#include "core/photo_import.h"
#include "text.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
const size_t MOST_CHARACTERS = 200;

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

ArgumentInfo daysArgument(bool required)
{
    ArgumentInfo result{"days", required ? "Days such as 2020-08-01" : "Only these days, such as 2020-08-01. Without it all days.",
        ArgumentType::List, required};
    result.min_items = 1;
    result.content = {ArgumentInfo{}};
    return result;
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

std::optional<std::chrono::year_month_day> toDay(const std::string & text)
{
    const auto number = [&](size_t start, size_t count) {
        int value = -1;
        const char * end = text.data() + start + count;
        const auto [stopped, error] = std::from_chars(text.data() + start, end, value);
        return error == std::errc() && stopped == end ? value : -1;
    };
    if (text.size() != 10 || text[4] != '-' || text[7] != '-')
        return std::nullopt;
    const int year = number(0, 4), month = number(5, 2), day = number(8, 2);
    if (year < 0 || month < 0 || day < 0)
        return std::nullopt;
    const std::chrono::year_month_day result{std::chrono::year(year), std::chrono::month(unsigned(month)), std::chrono::day(unsigned(day))};
    return result.ok() ? std::optional(result) : std::nullopt;
}

model::Result<ImportDays> daysOf(const Value::Object & values)
{
    ImportDays days;
    for (const Value & item : std::get<Value::List>(find(values, "days")->data))
    {
        const auto day = toDay(std::get<std::string>(item.data));
        if (!day)
            return invalid("days must be written as 2020-08-01");
        days.insert(*day);
    }
    return days;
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
        return std::unexpected(model::Error{model::ErrorCode::NotFound, "no camera is connected. It must be switched on, and Wi-Fi in "
            "the camera must be off"});
    if (name.empty() && cameras.size() == 1)
        return cameras.front();
    const auto camera = std::ranges::find(cameras, name, &ImportPlace::name);
    if (camera == cameras.end())
        return std::unexpected(model::Error{model::ErrorCode::NotFound, std::format("{}, connected: {}",
            name.empty() ? "there are several cameras" : "there is no such camera", names)});
    return *camera;
}

using SourceDone = std::function<void(std::shared_ptr<ImportSource>, const model::Result<ImportList> &)>;

void readSource(Workspace & workspace, const Value::Object & values, ImportTarget target, SourceDone done)
{
    const auto read = [&workspace, target = std::move(target), done](std::shared_ptr<ImportSource> source) {
        listImport(workspace, source, target, nullptr, nullptr,
            [source, done](const model::Result<ImportList> & list) { done(source, list); });
    };
    const Arguments arguments(values);
    const std::string & text = arguments.text("source");
    if (!isCameraSource(text))
        return read(openFolderSource(workspace.services().disk, workspace.services().source, arguments.folder("source")));
    const std::string name = text.substr(std::min(text.size(), CAMERA_SOURCE.size() + 1));
    listPlaces(workspace, [&workspace, name, read, done](const model::Result<std::vector<ImportPlace>> & places) {
        const auto camera = places.and_then([&](const auto & found) { return findCamera(found, name); });
        if (!camera)
            return done(nullptr, std::unexpected(camera.error()));
        read(openPlace(workspace.services(), *camera));
    });
}

Value dayToValue(const std::optional<std::chrono::year_month_day> & day)
{
    return day ? Value(std::format("{:%Y-%m-%d}", *day)) : Value();
}

void addAmounts(Value::Object & object, const NewFiles & files, const FileAmount & known, PairChoice choice)
{
    const FileAmount chosen = files.chosen(choice), left = files.left(choice);
    object.append_range(Value::Object{{"new", chosen.files}, {"new_size", chosen.bytes}, {"known", known.files},
        {"other_file_of_pair", left.files}});
}

void addVideos(Value::Object & object, const FileAmount & videos, const FileAmount & known)
{
    object.append_range(Value::Object{{"videos", videos.files}, {"videos_size", videos.bytes}, {"known_videos", known.files}});
}

Value describeList(const ImportList & list, PairChoice choice, bool with_files)
{
    Value::List days, unread;
    for (const ImportDay & day : list.counts.days)
    {
        Value::Object item{{"day", dayToValue(day.day)}, {"folder", day.folder.empty() ? Value() : Value(toUtf8(day.folder))}};
        addAmounts(item, day.new_files, day.known, choice);
        addVideos(item, day.videos, day.known_videos);
        if (with_files)
        {
            Value::List names;
            for (const ListedImport & file : list.files)
                if (file.day == day.day && !file.isKnown())
                    names.push_back(toUtf8(file.file.path));
            item.push_back({"new_files", std::move(names)});
        }
        days.push_back(std::move(item));
    }
    for (const fs::path & folder : list.counts.unread_folders)
        unread.push_back(toUtf8(folder));
    Value::Object result;
    addAmounts(result, list.counts.newFiles(), list.counts.known(), choice);
    addVideos(result, list.counts.videos, list.counts.known_videos);
    result.append_range(Value::Object{{"others", list.counts.others.files}, {"remembered", list.counts.remembered},
        {"unread_folders", std::move(unread)}, {"days", std::move(days)}});
    return result;
}

void listNewPhotos(Workspace & workspace, const Value::Object & values, Origin, CallDone done)
{
    const Arguments arguments(values);
    readSource(workspace, values, targetOf(arguments), [choice = choiceOf(arguments), with_files = isTrue(arguments, "files"),
        done = std::move(done)](const std::shared_ptr<ImportSource> &, const model::Result<ImportList> & list) {
        if (done)
            done(list.transform([&](const ImportList & found) { return describeList(found, choice, with_files); })
                .transform_error(safeError));
    });
}

void importPhotos(Workspace & workspace, const Value::Object & values, Origin, CallDone done)
{
    const Arguments arguments(values);
    ImportSelection selection{.choice = choiceOf(arguments), .videos = isTrue(arguments, "videos"),
        .again = isTrue(arguments, "again")};
    if (arguments.has("days"))
    {
        auto days = daysOf(values);
        if (!days)
            return answerWithError(workspace, days.error(), std::move(done));
        selection.days = std::move(*days);
    }
    const ImportOptions options{targetOf(arguments), isTrue(arguments, "jpegs_in_subfolder")};
    readSource(workspace, values, options.target, [&workspace, selection, options, done = std::move(done)](
        const std::shared_ptr<ImportSource> & source, const model::Result<ImportList> & list) {
            if (!list)
                return done ? done(std::unexpected(safeError(list.error()))) : void();
            startImport(workspace, source, choosePhotos(*list, selection), options,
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
    const auto days = daysOf(values);
    if (!days)
        return answerWithError(workspace, days.error(), std::move(done));
    readSource(workspace, values, {}, [&workspace, imported, videos = isTrue(arguments, "videos"), days = *days, done = std::move(done)](
        const std::shared_ptr<ImportSource> &, const model::Result<ImportList> & list) {
        if (!list)
            return done ? done(std::unexpected(safeError(list.error()))) : void();
        markDays(workspace, *list, days, videos, imported, [imported, done](const model::Result<size_t> & count) {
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
        {"list_import_sources", "The cameras on the USB cable and the memory cards that are connected now. The source is the value for the "
            "other commands. It asks nothing of a camera. A camera is only seen when it is switched on and its Wi-Fi is off.",
            {}, listImportSources, true},
        {"list_new_photos", "The photos on a camera, a memory card or in a folder that were not imported yet, as numbers of files "
            "and bytes for each day. Known files were imported, are in the folder of their day, or were marked. Other files are only "
            "counted, because import_photos never copies them, and videos only when it is told to: before the user formats a card, tell "
            "them about these, about other_file_of_pair and about unread_folders. The first list from a camera takes some seconds. "
            "When remembered is 0, nothing was imported yet, and read_collection should come first if the user has photos already.",
            {sourceArgument(), targetArgument(), formatArgument(), choiceArgument(),
             {"files", "Also the full path of every new file. Without it false.", ArgumentType::Boolean, false}},
            listNewPhotos, true},
        {"import_photos", "Starts to copy the new photos from a camera, memory card or folder to the folders of their days and returns the job, "
            "with one item for each file. See job_status, and list_new_photos for what is new. Nothing on the source is changed or "
            "deleted, and nothing is replaced: a name that is taken by another photo gets a number, such as \" (2)\". Every copy is read "
            "back and compared before it counts as imported. An existing folder with more behind the date, such as 2020_08_01 Balaton, "
            "is used. was_there means that the same file was in the folder already. There is no undo.",
            {sourceArgument(), targetArgument(), daysArgument(false), formatArgument(), choiceArgument(),
             videosArgument("Also copy videos, to the same folders. Without it false."),
             {"jpegs_in_subfolder", "Put the JPEG of a raw file into the subfolder JPEG or jpg of the day. Without it false.",
              ArgumentType::Boolean, false},
             {"again", "Also copy photos that were imported before, for example when they were deleted by mistake. Without it false.",
              ArgumentType::Boolean, false}},
            importPhotos, false, false, true},
        {"read_collection", "Starts to remember all photos and videos in a folder and the folders inside as imported, and returns the job. For the "
            "first use, so that photos the user has already are not new. It only reads the photos. Doing it again is harmless.",
            {{"folder", "Full path of the folder", ArgumentType::Folder}}, readCollection, false, false, true},
        {"mark_days_imported", "Makes all photos that a camera, memory card or folder has now from the given days count as imported without copying "
            "them, for example because the user has deleted these photos. Only do it when the user asks for it. With imported false the "
            "marks go away again, but not those of photos that were really imported.",
            {sourceArgument(), daysArgument(true), videosArgument("Also the videos of these days. Without it false."),
             {"imported", "False takes the marks away. Without it true.", ArgumentType::Boolean, false}},
            markDaysImported},
    };
}
}
