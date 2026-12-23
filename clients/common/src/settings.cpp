#include "common/settings.h"

#include <string>
#include <nlohmann/json.hpp>

namespace fs = std::filesystem;

namespace common
{
namespace
{
using Json = nlohmann::ordered_json;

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
    const Json folders = json->value("mcp", Json::object()).value("allowed_folders", Json());
    if (!folders.is_null() && !folders.is_array())
        return damaged(file);
    Settings settings;
    for (const Json & folder : folders)
    {
        if (!folder.is_string())
            return damaged(file);
        const std::string text = folder.get<std::string>();
        settings.mcp_folders.push_back(std::u8string(text.begin(), text.end()));
    }
    return settings;
}

model::Result<void> writeSettings(core::FileSystem & files, const fs::path & file, const Settings & settings)
{
    auto json = readJson(files, file);
    if (!json)
        return std::unexpected(json.error());
    Json folders = Json::array();
    for (const fs::path & folder : settings.mcp_folders)
        folders.push_back(core::toUtf8(folder));
    if (!json->contains("format_version"))
        (*json)["format_version"] = 1;
    (*json)["mcp"]["allowed_folders"] = std::move(folders);
    if (auto created = files.createFolders(file.parent_path()); !created)
        return created;
    return core::writeInOneStep(files, file, json->dump(4));
}
}
