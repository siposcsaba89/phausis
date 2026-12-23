#include "import_commands.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include "arguments.h"
#include "core/import_list.h"
#include "core/photo_import.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
using ListDone = std::function<void(model::Result<ImportList>)>;

std::unexpected<model::Error> invalid(std::string message)
{
    return std::unexpected(model::Error{model::ErrorCode::InvalidValue, std::move(message)});
}

ArgumentInfo sourceArgument()
{
    return {"source", "Full path of the memory card or folder with the new photos, with everything inside", ArgumentType::Folder};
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

void readSource(Workspace & workspace, const Value::Object & values, ImportTarget target, ListDone done)
{
    listImport(workspace, openFolderSource(workspace.services().disk, workspace.services().source, Arguments(values).folder("source")), std::move(target), nullptr,
        nullptr, std::move(done));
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

Value describeList(const ImportList & list, PairChoice choice, bool with_files)
{
    Value::List days, unread;
    for (const ImportDay & day : list.counts.days)
    {
        Value::Object item{{"day", dayToValue(day.day)}, {"folder", day.folder.empty() ? Value() : Value(toUtf8(day.folder))}};
        addAmounts(item, day.new_files, day.known, choice);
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
    result.append_range(Value::Object{{"videos", list.counts.videos.files}, {"videos_size", list.counts.videos.bytes},
        {"others", list.counts.others.files}, {"unread_folders", std::move(unread)}, {"days", std::move(days)}});
    return result;
}

void listNewPhotos(Workspace & workspace, const Value::Object & values, Origin, CallDone done)
{
    const Arguments arguments(values);
    const bool with_files = arguments.has("files") && arguments.boolean("files");
    readSource(workspace, values, targetOf(arguments), [choice = choiceOf(arguments), with_files, done = std::move(done)](
        const model::Result<ImportList> & list) {
        if (done)
            done(list.transform([&](const ImportList & found) { return describeList(found, choice, with_files); })
                .transform_error(safeError));
    });
}

void importPhotos(Workspace & workspace, const Value::Object & values, Origin, CallDone done)
{
    const Arguments arguments(values);
    ImportSelection selection{.choice = choiceOf(arguments), .again = arguments.has("again") && arguments.boolean("again")};
    if (arguments.has("days"))
    {
        auto days = daysOf(values);
        if (!days)
            return answerWithError(workspace, days.error(), std::move(done));
        selection.days = std::move(*days);
    }
    const ImportOptions options{targetOf(arguments), arguments.has("jpegs_in_subfolder") && arguments.boolean("jpegs_in_subfolder")};
    const auto source = openFolderSource(workspace.services().disk, workspace.services().source, arguments.folder("source"));
    listImport(workspace, source, options.target, nullptr, nullptr,
        [&workspace, source, selection, options, done = std::move(done)](const model::Result<ImportList> & list) {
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
    readSource(workspace, values, {}, [&workspace, imported, days = *days, done = std::move(done)](
        const model::Result<ImportList> & list) {
        if (!list)
            return done ? done(std::unexpected(safeError(list.error()))) : void();
        markDays(workspace, *list, days, imported, [imported, done](const model::Result<size_t> & count) {
            if (done)
                done(count.transform([&](size_t files) { return Value(Value::Object{{"imported", imported}, {"files", files}}); })
                    .transform_error(safeError));
        });
    });
}

void readCollection(Workspace & workspace, const Value::Object & values, Origin, CallDone done)
{
    answerWithJob(workspace, [&workspace, folder = Arguments(values).folder("folder")] {
        return startReadingCollection(workspace, folder);
    }, std::move(done));
}
}

std::vector<CommandInfo> importCommands()
{
    return {
        {"list_new_photos", "The photos on a memory card or in a folder that were not imported yet, as numbers of files and bytes for "
            "each day. Known files were imported, are in the folder of their day, or were marked. Videos and other files are only "
            "counted, because import_photos does not copy them: before the user formats a card, tell them about these, about "
            "other_file_of_pair and about unread_folders.",
            {sourceArgument(), targetArgument(), formatArgument(), choiceArgument(),
             {"files", "Also the full path of every new file. Without it false.", ArgumentType::Boolean, false}},
            listNewPhotos, true},
        {"import_photos", "Starts to copy the new photos from a memory card or folder to the folders of their days and returns the job, "
            "with one item for each file. See job_status, and list_new_photos for what is new. Nothing on the source is changed or "
            "deleted, and nothing is replaced: a name that is taken by another photo gets a number, such as \" (2)\". Every copy is read "
            "back and compared before it counts as imported. An existing folder with more behind the date, such as 2020_08_01 Balaton, "
            "is used. was_there means that the same file was in the folder already. There is no undo.",
            {sourceArgument(), targetArgument(), daysArgument(false), formatArgument(), choiceArgument(),
             {"jpegs_in_subfolder", "Put the JPEG of a raw file into the subfolder JPEG or jpg of the day. Without it false.",
              ArgumentType::Boolean, false},
             {"again", "Also copy photos that were imported before, for example when they were deleted by mistake. Without it false.",
              ArgumentType::Boolean, false}},
            importPhotos, false, false, true},
        {"read_collection", "Starts to remember all photos in a folder and the folders inside as imported, and returns the job. For the "
            "first use, so that photos the user has already are not new. It only reads the photos. Doing it again is harmless.",
            {{"folder", "Full path of the folder", ArgumentType::Folder}}, readCollection, false, false, true},
        {"mark_days_imported", "Makes all files that a memory card or folder has now from the given days count as imported without copying "
            "them, for example because the user has deleted these photos. Only do it when the user asks for it. With imported false the "
            "marks go away again, but not those of photos that were really imported.",
            {sourceArgument(), daysArgument(true),
             {"imported", "False takes the marks away. Without it true.", ArgumentType::Boolean, false}},
            markDaysImported},
    };
}
}
