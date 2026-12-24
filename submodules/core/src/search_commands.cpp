#include "search_commands.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <limits>
#include <string>
#include <utility>
#include "arguments.h"
#include "core/photo_search.h"
#include "edit_format.h"
#include "import_commands.h"
#include "text.h"

namespace core
{
namespace
{
const size_t MAX_TEXT = 200;
const std::string_view RAW_KIND = "raw", JPEG_KIND = "jpeg";
const int64_t PAGE = 100;
const int64_t LARGEST_PAGE = 500;
/// Clients of MCP often give up after a minute.
constexpr std::chrono::seconds LONGEST_READING{20};

const std::vector<std::pair<std::string_view, SortBy>> ORDERS = {{"capture_time", SortBy::Time}, {"name", SortBy::Name},
    {"rating", SortBy::Rating}, {"sharpness", SortBy::Sharpness}};

std::vector<std::string_view> orderNames()
{
    std::vector<std::string_view> names;
    for (const auto & [name, order] : ORDERS)
        names.push_back(name);
    return names;
}

std::optional<model::Error> readDay(const Arguments & arguments, std::string_view name, std::optional<std::chrono::year_month_day> & day)
{
    if (!arguments.has(name))
        return std::nullopt;
    day = parseDay(arguments.text(name));
    if (day)
        return std::nullopt;
    return model::Error{model::ErrorCode::InvalidValue, std::format("{} must be written as 2020-08-01", name)};
}

model::Result<PhotoSearch> toSearch(const Value::Object & values)
{
    const Arguments arguments(values);
    PhotoSearch search;
    if (arguments.has("folder"))
        search.folder = arguments.folder("folder");
    search.with_subfolders = arguments.has("subfolders") && arguments.boolean("subfolders");
    if (arguments.has("known_in"))
    {
        search.known_in.emplace();
        for (model::PhotoId & folder : arguments.photos("known_in"))
            search.known_in->push_back(std::move(folder.path));
    }
    const auto text = [&](std::string_view name) { return arguments.has(name) ? arguments.text(name) : std::string(); };
    const auto number = [&](std::string_view name) {
        return arguments.has(name) ? std::optional(static_cast<int32_t>(arguments.integer(name))) : std::nullopt;
    };
    search.name = text("name");
    PhotoFilter & filter = search.filter;
    filter.min_rating = number("min_rating").value_or(filter.min_rating);
    filter.max_rating = number("max_rating").value_or(filter.max_rating);
    if (arguments.has("flags"))
        for (const Value & item : std::get<Value::List>(find(values, "flags")->data))
            for (const Flag flag : {Flag::None, Flag::Picked, Flag::Rejected})
                if (std::get<std::string>(item.data) == toText(flag))
                    filter.flags.insert(flag);
    if (arguments.has("edited"))
        filter.is_edited = arguments.boolean("edited");
    if (arguments.has("kind"))
        filter.is_jpeg = arguments.text("kind") == JPEG_KIND;
    filter.camera = text("camera");
    filter.lens = text("lens");
    filter.min_iso = number("min_iso");
    filter.max_iso = number("max_iso");
    if (const auto problem = readDay(arguments, "from", filter.from))
        return std::unexpected(*problem);
    if (const auto problem = readDay(arguments, "to", filter.to))
        return std::unexpected(*problem);
    if (arguments.has("sort_by"))
        search.sort_by = std::ranges::find(ORDERS, arguments.text("sort_by"), &std::pair<std::string_view, SortBy>::first)->second;
    search.descending = arguments.has("descending") && arguments.boolean("descending");
    return search;
}

Value describe(const CataloguedPhoto & found)
{
    const PhotoDetails details = found.facts.details.value_or(PhotoDetails());
    const auto numberOrNull = [](const auto & value) { return value ? Value(*value) : Value(); };
    const auto textOrNull = [](const std::string & text) { return text.empty() ? Value() : Value(safeText(text, MAX_TEXT)); };
    return Value::Object{
        {"photo", toUtf8(found.photo.photo.path)},
        {"kind", kindOf(found.photo.photo)},
        {"editable", !model::isJpegName(found.photo.photo.path)},
        {"rating", found.photo.mark.rating},
        {"flag", toText(found.photo.mark.flag)},
        {"edited", found.photo.is_edited},
        {"capture_time", details.capture_time ? Value(std::format("{:%Y-%m-%dT%H:%M:%S}", *details.capture_time)) : Value()},
        {"camera", textOrNull(details.camera)},
        {"lens", textOrNull(details.lens)},
        {"iso", numberOrNull(details.iso)},
        {"shutter_seconds", numberOrNull(details.shutter_seconds)},
        {"aperture", numberOrNull(details.aperture)},
        {"focal_length", numberOrNull(details.focal_length)},
        {"sharpness", found.facts.sharpness ? Value(shortDouble(*found.facts.sharpness)) : Value()},
    };
}

void findPhotos(Workspace & workspace, const Value::Object & values, Origin, CallDone done)
{
    auto search = toSearch(values);
    if (!search)
        return workspace.post([error = search.error(), done = std::move(done)] {
            if (done)
                done(std::unexpected(error));
        });
    const Arguments arguments(values);
    const size_t limit = size_t(arguments.has("limit") ? arguments.integer("limit") : PAGE);
    const size_t offset = size_t(arguments.has("offset") ? arguments.integer("offset") : 0);
    searchPhotos(workspace, std::move(*search), LONGEST_READING, [limit, offset, done = std::move(done)](
        const model::Result<PhotoSearchResult> & result) {
        if (!done)
            return;
        if (!result)
            return done(std::unexpected(safeError(result.error())));
        const size_t total = result->photos.size(), start = std::min(offset, total), end = start + std::min(limit, total - start);
        Value::List photos;
        for (size_t i = start; i < end; ++i)
            photos.push_back(describe(result->photos[i]));
        done(Value(Value::Object{{"total", total}, {"searched", result->searched}, {"unread", result->unread},
            {"unreadable", result->unreadable}, {"next_offset", end < total ? Value(end) : Value()}, {"photos", std::move(photos)}}));
    });
}

ArgumentInfo limited(std::string name, std::string description, double min, double max)
{
    return {std::move(name), std::move(description), ArgumentType::Integer, false, min, max};
}

ArgumentInfo knownInArgument()
{
    ArgumentInfo result{"known_in", "Without a folder: only known photos in these folders and everything inside. Without it all that are "
        "allowed.", ArgumentType::List, false};
    result.content = {ArgumentInfo{"", "", ArgumentType::Folder}};
    result.is_allowed_folders = true;
    return result;
}

ArgumentInfo flagsArgument()
{
    ArgumentInfo result{"flags", "Only photos with one of these flags", ArgumentType::List, false};
    result.min_items = 1;
    result.content = {ArgumentInfo{"", "", ArgumentType::Text, true, {}, {}, {toText(Flag::None), toText(Flag::Picked), toText(Flag::Rejected)}}};
    return result;
}
}

std::string_view kindOf(const model::PhotoId & photo)
{
    return model::isJpegName(photo.path) ? JPEG_KIND : RAW_KIND;
}

std::vector<CommandInfo> searchCommands()
{
    const double most = std::numeric_limits<int32_t>::max();
    return {
        {"find_photos", "Finds photos by rating, flag, camera, lens, ISO, day, name and whether they are edited. A photo must fit "
            "everything that is given. With a folder it searches there, without one in all folders PixelLight has listed before. The "
            "answer has a page of photos, total, and next_offset for the next page. unread: photos whose data was not read yet, "
            "because there are many new ones. They fit no filter for camera, lens, ISO or day, so call it again. sharpness is null until "
            "measure_sharpness was used. kind is raw, or jpeg for a JPEG without a raw file, which can be viewed and rated but not edited.",
            {{"folder", "Full path of the folder", ArgumentType::Folder, false},
             {"subfolders", "Also search the folders inside. Without it false.", ArgumentType::Boolean, false},
             knownInArgument(),
             {"name", "A part of the file name. Capital letters do not matter.", ArgumentType::Text, false},
             limited("min_rating", "Fewest stars", 0.0, Mark::MAX_RATING),
             limited("max_rating", "Most stars", 0.0, Mark::MAX_RATING),
             flagsArgument(),
             {"edited", "True: only photos that look different from the unedited ones, false: only the others", ArgumentType::Boolean, false},
             {"kind", "raw: only raw photos, jpeg: only JPEGs without a raw file. Without it both.", ArgumentType::Text, false, {}, {},
                 {RAW_KIND, JPEG_KIND}},
             {"camera", "Whole name as in the results", ArgumentType::Text, false},
             {"lens", "Whole name as in the results", ArgumentType::Text, false},
             limited("min_iso", "Lowest ISO", 0.0, most),
             limited("max_iso", "Highest ISO", 0.0, most),
             {"from", "First day, such as 2020-08-01", ArgumentType::Text, false},
             {"to", "Last day, such as 2020-08-31", ArgumentType::Text, false},
             {"sort_by", "Without it capture_time. Photos without a value are last. The sharpness compares photos of one camera and a "
                 "similar subject, such as a series. Between different subjects it says little, and a low value does not mean that "
                 "a photo is blurred.", ArgumentType::Text, false, {}, {}, orderNames()},
             {"descending", "Largest, newest or last first. Without it false.", ArgumentType::Boolean, false},
             limited("limit", std::format("Photos on a page, {} without it", PAGE), 1.0, double(LARGEST_PAGE)),
             limited("offset", "How many photos to leave out, from next_offset", 0.0, most)},
            findPhotos, true},
        {"measure_sharpness", "Starts to calculate the sharpness of photos for find_photos and returns the job. See job_status. It takes up to a "
            "second for each photo and is remembered. Useful to compare photos of the same subject.",
            {photosArgument("photos", "Full paths of the photos")},
            [](Workspace & workspace, const Value::Object & values, Origin, CallDone done) {
                answerWithJob(workspace, [&workspace, photos = Arguments(values).photos("photos")] {
                    return startMeasuring(workspace, photos);
                }, std::move(done));
            }, false, false, true},
    };
}
}
