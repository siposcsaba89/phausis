#include "common/settings.h"

#include <chrono>
#include <string>
#include <thread>
#include <type_traits>
#include <optional>
#include <utility>
#include <nlohmann/json.hpp>
#include "common/data_lock.h"

namespace fs = std::filesystem;

namespace common
{
namespace
{
using Json = nlohmann::ordered_json;

constexpr int LOCK_TRIES = 100;
constexpr std::chrono::milliseconds LOCK_PAUSE{20};

std::unexpected<model::Error> damaged(const fs::path & file)
{
    return std::unexpected(model::Error{model::ErrorCode::Corrupt,
        "the settings file " + core::toUtf8(file) + " is damaged"});
}

model::Result<Json> readJson(core::FileSystem & files, const fs::path & file)
{
    const auto text = files.read(file);
    if (!text && text.error().code == model::ErrorCode::NotFound)
        return Json::object();
    if (!text)
        return std::unexpected(text.error());
    Json json = Json::parse(*text, nullptr, false);
    if (!json.is_object() || (json.contains("mcp") && !json["mcp"].is_object()))
        return damaged(file);
    return json;
}

fs::path toPath(const Json & json)
{
    const std::string text = json.get<std::string>();
    return std::u8string(text.begin(), text.end());
}

Json toJson(const std::vector<fs::path> & paths)
{
    Json json = Json::array();
    for (const fs::path & path : paths)
        json.push_back(core::toUtf8(path));
    return json;
}

std::vector<std::string> toNames(const Json & json)
{
    std::vector<std::string> names;
    for (const Json & name : json)
        if (name.is_string())
            names.push_back(name.get<std::string>());
    return names;
}

EditorSettings toEditor(const Json & json)
{
    EditorSettings editor;
    if (json.contains("curve_background") && json["curve_background"].is_string())
        editor.curve_background = json["curve_background"].get<std::string>();
    if (json.contains("histogram_area") && json["histogram_area"].is_string())
        editor.histogram_area = json["histogram_area"].get<std::string>();
    if (json.contains("map_shown") && json["map_shown"].is_boolean())
        editor.map_shown = json["map_shown"].get<bool>();
    if (json.contains("folded") && json["folded"].is_array())
        editor.folded = toNames(json["folded"]);
    if (json.contains("section_order") && json["section_order"].is_array())
        editor.section_order = toNames(json["section_order"]);
    return editor;
}

ExportSettings toExport(const Json & json)
{
    ExportSettings settings;
    const auto number = [&](const char * name, int smallest, int largest) -> std::optional<int> {
        if (!json.contains(name) || !json[name].is_number_integer())
            return std::nullopt;
        const auto value = json[name].get<int64_t>();
        return value < smallest || value > largest ? std::nullopt : std::optional(int(value));
    };
    if (json.contains("beside_photos") && json["beside_photos"].is_boolean())
        settings.beside_photos = json["beside_photos"].get<bool>();
    if (json.contains("folder") && json["folder"].is_string())
        settings.folder = toPath(json["folder"]);
    settings.beside_photos |= !settings.folder;
    settings.longest_side = number("longest_side", 16, 65535);
    if (json.contains("format") && json["format"] == "tiff")
        settings.format = ExportFormat::Tiff;
    for (const auto & [space, name] : color::OUTPUT_SPACE_NAMES)
        if (json.contains("colours") && json["colours"] == std::string(name))
            settings.colours = space;
    settings.quality = number("quality", 1, 100).value_or(settings.quality);
    return settings;
}

constexpr std::pair<core::NumberPart, const char *> NUMBER_PARTS[] = {{core::NumberPart::None, "none"},
    {core::NumberPart::Original, "original"}, {core::NumberPart::Counter, "counter"}};

RenameSettings toRenaming(const Json & json)
{
    RenameSettings settings;
    if (json.contains("date") && json["date"].is_boolean())
        settings.has_date = json["date"].get<bool>();
    for (const auto & [number, name] : NUMBER_PARTS)
        if (json.contains("number") && json["number"] == name)
            settings.number = number;
    return settings;
}

constexpr std::pair<core::PairChoice, const char *> PAIR_CHOICES[] = {{core::PairChoice::Both, "both"},
    {core::PairChoice::Raw, "raw"}, {core::PairChoice::Jpeg, "jpeg"}};

ImportSettings toImporting(const Json & json)
{
    ImportSettings settings;
    if (json.contains("folder") && json["folder"].is_string())
        settings.folder = toPath(json["folder"]);
    if (json.contains("folder_format") && json["folder_format"].is_string())
        if (const std::string format = json["folder_format"].get<std::string>(); core::exampleOf(format))
            settings.folder_format = format;
    for (const auto & [files, name] : PAIR_CHOICES)
        if (json.contains("files") && json["files"] == name)
            settings.files = files;
    for (const auto & [name, value] : {std::pair("jpegs_in_subfolder", &settings.jpegs_in_subfolder), {"videos", &settings.videos}})
        if (json.contains(name) && json[name].is_boolean())
            *value = json[name].get<bool>();
    return settings;
}

UpdateSettings toUpdates(const Json & json)
{
    UpdateSettings settings;
    if (json.contains("allowed") && json["allowed"].is_boolean())
        settings.is_allowed = json["allowed"].get<bool>();
    if (json.contains("last_check") && json["last_check"].is_number_integer())
        settings.last_check_unix_time = std::max<int64_t>(json["last_check"].get<int64_t>(), 0);
    if (json.contains("skipped") && json["skipped"].is_string())
        settings.skipped_version = json["skipped"].get<std::string>();
    return settings;
}

constexpr std::pair<core::SortBy, const char *> ORDERS[] = {{core::SortBy::Time, "time"}, {core::SortBy::Name, "name"},
    {core::SortBy::Rating, "rating"}, {core::SortBy::Sharpness, "sharpness"}};

GallerySettings toGallery(const Json & json)
{
    GallerySettings gallery;
    const auto read = [&](const char * name, auto & value) {
        if (json.contains(name) && json[name].type() == Json(value).type())
            value = json[name].get<std::remove_reference_t<decltype(value)>>();
    };
    const auto read_number = [&](const char * name, float & value) {
        if (json.contains(name) && json[name].is_number())
            value = json[name].get<float>();
    };
    const auto read_paths = [&](const char * name, std::vector<fs::path> & paths) {
        if (json.contains(name) && json[name].is_array())
            for (const Json & path : json[name])
                if (path.is_string())
                    paths.push_back(toPath(path));
    };
    if (json.contains("last_folder") && json["last_folder"].is_string())
        gallery.last_folder = toPath(json["last_folder"]);
    read_paths("favourites", gallery.favourites);
    read_paths("recent_folders", gallery.recent);
    read("folders_shown", gallery.folders_shown);
    read_number("folders_width", gallery.folders_width);
    read("include_subfolders", gallery.include_subfolders);
    read("info_shown", gallery.info_shown);
    read("filmstrip_shown", gallery.filmstrip_shown);
    read_number("filmstrip_height", gallery.filmstrip_height);
    read_number("filmstrip_height_upright", gallery.filmstrip_height_upright);
    read("next_after_mark", gallery.next_after_mark);
    read("touch_next_after_mark", gallery.touch_next_after_mark);
    read_number("thumbnail_size", gallery.thumbnail_size);
    if (json.contains("sort_by"))
        for (const auto & [order, name] : ORDERS)
            if (json["sort_by"] == name)
                gallery.sort_by = order;
    read("descending", gallery.descending);
    read("group_bursts", gallery.group_bursts);
    if (json.contains("burst_pause"))
        for (const int pause : {1, 2, 5})
            if (json["burst_pause"] == pause)
                gallery.burst_pause = pause;
    return gallery;
}

void store(Json & json, const GallerySettings & gallery)
{
    if (!json.is_object())
        json = Json::object();
    if (gallery.last_folder)
        json["last_folder"] = core::toUtf8(*gallery.last_folder);
    json["favourites"] = toJson(gallery.favourites);
    json["recent_folders"] = toJson(gallery.recent);
    json["folders_shown"] = gallery.folders_shown;
    json["folders_width"] = gallery.folders_width;
    json["include_subfolders"] = gallery.include_subfolders;
    json.erase("with_subfolders");
    json["info_shown"] = gallery.info_shown;
    json["filmstrip_shown"] = gallery.filmstrip_shown;
    json["filmstrip_height"] = gallery.filmstrip_height;
    json["filmstrip_height_upright"] = gallery.filmstrip_height_upright;
    json["next_after_mark"] = gallery.next_after_mark;
    json["touch_next_after_mark"] = gallery.touch_next_after_mark;
    json["thumbnail_size"] = gallery.thumbnail_size;
    json["group_bursts"] = gallery.group_bursts;
    json["burst_pause"] = gallery.burst_pause;
    for (const auto & [order, name] : ORDERS)
        if (gallery.sort_by == order)
            json["sort_by"] = name;
    json["descending"] = gallery.descending;
}

void store(Json & json, const ExportSettings & settings)
{
    if (!json.is_object())
        json = Json::object();
    json["beside_photos"] = settings.beside_photos;
    if (settings.folder)
        json["folder"] = core::toUtf8(*settings.folder);
    json["longest_side"] = settings.longest_side ? Json(*settings.longest_side) : Json();
    json["format"] = settings.format == ExportFormat::Tiff ? "tiff" : "jpeg";
    for (const auto & [space, name] : color::OUTPUT_SPACE_NAMES)
        if (settings.colours == space)
            json["colours"] = name;
    json["quality"] = settings.quality;
}

void store(Json & json, const RenameSettings & settings)
{
    if (!json.is_object())
        json = Json::object();
    json["date"] = settings.has_date;
    for (const auto & [number, name] : NUMBER_PARTS)
        if (settings.number == number)
            json["number"] = name;
}

void store(Json & json, const ImportSettings & settings)
{
    if (!json.is_object())
        json = Json::object();
    if (settings.folder)
        json["folder"] = core::toUtf8(*settings.folder);
    json["folder_format"] = settings.folder_format;
    for (const auto & [files, name] : PAIR_CHOICES)
        if (settings.files == files)
            json["files"] = name;
    json["jpegs_in_subfolder"] = settings.jpegs_in_subfolder;
    json["videos"] = settings.videos;
}

void store(Json & json, const UpdateSettings & settings)
{
    if (!json.is_object())
        json = Json::object();
    if (settings.is_allowed)
        json["allowed"] = *settings.is_allowed;
    json["last_check"] = settings.last_check_unix_time;
    json["skipped"] = settings.skipped_version;
}

void store(Json & json, const decltype(Settings::keys) & old, const decltype(Settings::keys) & keys)
{
    if (!json.is_object())
        json = Json::object();
    for (const auto & [action, before] : old)
        if (!keys.contains(action))
            json.erase(action);
    for (const auto & [action, names] : keys)
        json[action] = names;
}

model::Result<Settings> toSettings(const Json & json, const fs::path & file)
{
    const Json folders = json.value("mcp", Json::object()).value("allowed_folders", Json());
    if (!folders.is_null() && !folders.is_array())
        return damaged(file);
    Settings settings;
    for (const Json & folder : folders)
    {
        if (!folder.is_string())
            return damaged(file);
        settings.mcp_folders.push_back(toPath(folder));
    }
    if (json.contains("gallery") && json["gallery"].is_object())
        settings.gallery = toGallery(json["gallery"]);
    if (json.contains("editor") && json["editor"].is_object())
        settings.editor = toEditor(json["editor"]);
    if (json.contains("export") && json["export"].is_object())
        settings.exporting = toExport(json["export"]);
    if (json.contains("rename") && json["rename"].is_object())
        settings.renaming = toRenaming(json["rename"]);
    if (json.contains("import") && json["import"].is_object())
        settings.importing = toImporting(json["import"]);
    if (json.contains("updates") && json["updates"].is_object())
        settings.updates = toUpdates(json["updates"]);
    if (json.contains("language") && json["language"].is_string())
        settings.language = json["language"].get<std::string>();
    if (json.contains("layout") && json["layout"].is_string())
        settings.layout = json["layout"].get<std::string>();
    if (json.contains("slider_hold") && json["slider_hold"].is_number_integer())
        settings.slider_hold = int(std::clamp<int64_t>(json["slider_hold"].get<int64_t>(), 0, 500));
    if (json.contains("screen_colours") && json["screen_colours"].is_object())
        for (const auto & [screen, choice] : json["screen_colours"].items())
            if (choice.is_string())
                settings.screen_colours[screen] = choice.get<std::string>();
    if (json.contains("graphics_chip") && json["graphics_chip"].is_object())
        if (const Json & chip = json["graphics_chip"]; chip.contains("id") && chip["id"].is_string() && chip.contains("name") &&
            chip["name"].is_string())
            settings.graphics_chip = {chip["id"].get<std::string>(), chip["name"].get<std::string>()};
    if (json.contains("window") && json["window"].is_object())
    {
        const Json & window = json["window"];
        const auto number = [&](const char * name) -> std::optional<int> {
            if (!window.contains(name) || !window[name].is_number_integer())
                return std::nullopt;
            return int(std::clamp<int64_t>(window[name].get<int64_t>(), -100000, 100000));
        };
        const auto width = number("width"), height = number("height"), x = number("x"), y = number("y");
        if (width && height && *width > 0 && *height > 0)
            settings.window = {.width = *width, .height = *height, .has_position = x && y, .x = x && y ? *x : 0, .y = x && y ? *y : 0,
                .is_maximised = window.contains("maximised") && window["maximised"] == true};
    }
    if (json.contains("keys") && json["keys"].is_object())
        for (const auto & [action, keys] : json["keys"].items())
            if (keys.is_array())
                settings.keys[action] = toNames(keys);
    return settings;
}

model::Result<DataLock> waitForLock(const fs::path & folder)
{
    auto lock = DataLock::take(folder, "settings.lock");
    for (int i = 1; !lock && lock.error().code == model::ErrorCode::AccessDenied && i < LOCK_TRIES; ++i)
    {
        std::this_thread::sleep_for(LOCK_PAUSE);
        lock = DataLock::take(folder, "settings.lock");
    }
    return lock;
}
}

fs::path defaultSettingsFile()
{
    return core::applicationDataFolder() / "settings.json";
}

model::Result<Settings> readSettings(core::FileSystem & files, const fs::path & file)
{
    const auto json = readJson(files, file);
    if (!json)
        return std::unexpected(json.error());
    return toSettings(*json, file);
}

model::Result<Settings> parseSettings(std::string_view text)
{
    const Json json = Json::parse(text, nullptr, false);
    if (!json.is_object() || (json.contains("mcp") && !json["mcp"].is_object()))
        return damaged({});
    return toSettings(json, {});
}

model::Result<Settings> changeSettings(core::FileSystem & files, const fs::path & file,
    const std::function<model::Result<void>(Settings &)> & change)
{
    const auto lock = waitForLock(file.parent_path());
    if (!lock)
        return std::unexpected(lock.error());
    auto json = readJson(files, file);
    if (!json)
        return std::unexpected(json.error());
    auto settings = toSettings(*json, file);
    if (!settings)
        return settings;
    const Settings old = *settings;
    if (const auto changed = change(*settings); !changed)
        return std::unexpected(changed.error());
    if (!json->contains("format_version"))
        (*json)["format_version"] = 1;
    if (settings->mcp_folders != old.mcp_folders)
        (*json)["mcp"]["allowed_folders"] = toJson(settings->mcp_folders);
    if (settings->gallery != old.gallery)
        store((*json)["gallery"], settings->gallery);
    if (settings->editor != old.editor)
    {
        Json & editor = (*json)["editor"];
        if (!editor.is_object())
            editor = Json::object();
        editor["curve_background"] = settings->editor.curve_background;
        if (settings->editor.folded)
            editor["folded"] = *settings->editor.folded;
        editor["section_order"] = settings->editor.section_order;
        editor["histogram_area"] = settings->editor.histogram_area;
        editor["map_shown"] = settings->editor.map_shown;
    }
    if (settings->exporting != old.exporting)
        store((*json)["export"], settings->exporting);
    if (settings->renaming != old.renaming)
        store((*json)["rename"], settings->renaming);
    if (settings->importing != old.importing)
        store((*json)["import"], settings->importing);
    if (settings->updates != old.updates)
        store((*json)["updates"], settings->updates);
    if (settings->language != old.language)
        (*json)["language"] = settings->language;
    if (settings->layout != old.layout)
        (*json)["layout"] = settings->layout;
    if (settings->slider_hold != old.slider_hold)
        (*json)["slider_hold"] = settings->slider_hold;
    if (settings->screen_colours != old.screen_colours)
        (*json)["screen_colours"] = settings->screen_colours;
    if (settings->graphics_chip != old.graphics_chip)
        (*json)["graphics_chip"] = {{"id", settings->graphics_chip.id}, {"name", settings->graphics_chip.name}};
    if (const WindowPlace & window = settings->window; window != old.window)
    {
        (*json)["window"] = {{"width", window.width}, {"height", window.height}, {"maximised", window.is_maximised}};
        if (window.has_position)
        {
            (*json)["window"]["x"] = window.x;
            (*json)["window"]["y"] = window.y;
        }
    }
    if (settings->keys != old.keys)
        store((*json)["keys"], old.keys, settings->keys);
    if (const auto written = core::writeInOneStep(files, file, json->dump(4)); !written)
        return std::unexpected(written.error());
    return settings;
}
}
