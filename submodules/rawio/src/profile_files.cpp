#include "rawio/profile_files.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>
#include <color/camera_look.h>
#include <nlohmann/json.hpp>
#include "failure.h"

namespace fs = std::filesystem;
using nlohmann::json;

namespace rawio
{
namespace
{
const uint32_t MAX_DIVISIONS = 1024;
const int MATRIX_DEPTH = 2;
const size_t BLOCK_SIZE = 1 << 16;

struct Profile
{
    color::ProfileInfo info;
    std::vector<std::string> cameras;
    color::CameraLookData look;
    json content;
};

class Store : public color::ProfileStore
{
public:
    explicit Store(std::vector<Profile> profiles) : m_profiles(std::move(profiles)) {}

    std::vector<color::ProfileInfo> list(const std::string & camera_model) const override
    {
        std::vector<color::ProfileInfo> result;
        for (const Profile & profile : m_profiles)
            if (std::ranges::contains(profile.cameras, camera_model))
                result.push_back(profile.info);
        return result;
    }

    std::expected<color::CameraProfile, std::string> build(const color::ProfileId & id,
        const color::CameraProfile & calibration) const override
    {
        for (const Profile & profile : m_profiles)
            if (profile.info.id == id)
                return color::makeCameraLookProfile(profile.look, calibration);
        return std::unexpected("this profile is not installed");
    }
private:
    std::vector<Profile> m_profiles;
};

[[noreturn]] void reject(const std::string & message)
{
    throw Failure(model::ErrorCode::InvalidValue, message);
}

std::string readText(const fs::path & path)
{
    const FilePtr file = openForReading(path);
    std::string text;
    size_t count = 0;
    do
    {
        const size_t before = text.size();
        text.resize(before + BLOCK_SIZE);
        count = std::fread(text.data() + before, 1, BLOCK_SIZE, file.get());
        text.resize(before + count);
    } while (count == BLOCK_SIZE);
    if (std::ferror(file.get()))
        throw Failure(model::ErrorCode::IoFailure, "cannot read the file");
    return text;
}

const json & member(const json & object, const char * name)
{
    if (!object.is_object() || !object.contains(name))
        reject(std::string("\"") + name + "\" is missing");
    return object[name];
}

std::string textOf(const json & object, const char * name)
{
    const json & value = member(object, name);
    if (!value.is_string() || value.get_ref<const std::string &>().empty())
        reject(std::string("\"") + name + "\" must be a text");
    return value.get<std::string>();
}

void appendNumbers(const json & node, int depth, std::vector<float> & values)
{
    if (node.is_array() && depth > 0)
    {
        for (const json & child : node)
            appendNumbers(child, depth - 1, values);
        return;
    }
    if (!node.is_number())
        reject("number expected");
    const float value = static_cast<float>(node.get<double>());
    if (!std::isfinite(value))
        reject("number out of range");
    values.push_back(value);
}

std::vector<float> numbers(const json & object, const char * name, size_t count = 0)
{
    std::vector<float> values;
    appendNumbers(member(object, name), MATRIX_DEPTH, values);
    if (values.empty() || (count != 0 && values.size() != count))
        reject(std::string("\"") + name + "\" has a wrong number of values");
    return values;
}

template <size_t N>
void readArray(const json & object, const char * name, std::array<float, N> & values)
{
    std::ranges::copy(numbers(object, name, N), values.begin());
}

color::HueSatMap readHueSatMap(const json & node)
{
    const std::vector<float> dims = numbers(node, "dims", 3);
    for (float d : dims)
        if (d < 1.0f || d > MAX_DIVISIONS)
            reject("bad hue/sat map size");
    color::HueSatMap map;
    map.hue_divisions = static_cast<uint32_t>(dims[0]);
    map.sat_divisions = static_cast<uint32_t>(dims[1]);
    map.val_divisions = static_cast<uint32_t>(dims[2]);
    map.hue_step = map.sat_divisions;
    map.val_step = map.hue_step * map.hue_divisions;
    const size_t count = static_cast<size_t>(map.val_step) * map.val_divisions;
    const std::vector<float> data = numbers(node, "data", count * 3);
    map.deltas.resize(count);
    for (size_t i = 0; i < count; ++i)
        map.deltas[i] = {data[i * 3], data[i * 3 + 1], data[i * 3 + 2], 0.0f};
    return map;
}

color::CameraLookData readLook(const json & root)
{
    color::CameraLookData data;
    if (root.contains("picture_style"))
        data.picture_style = textOf(root, "picture_style");
    data.provisional = !root.contains("quality") || textOf(root, "quality") != "good";
    data.camera_to_srgb = Eigen::Map<const Eigen::Matrix<float, 3, 3, Eigen::RowMajor>>(
        numbers(root, "matrix_cam_wb_to_srgb", 9).data());
    const json & curve = member(root, "tone_curve");
    data.curve_x = numbers(curve, "x");
    data.curve_y = numbers(curve, "y", data.curve_x.size());
    if (root.contains("colour_stage"))
    {
        const json & stage = root["colour_stage"];
        data.colour_stage.emplace();
        readArray(stage, "luma_weights", data.colour_stage->luma_weights);
        readArray(stage, "chroma_matrix_cb_cr", data.colour_stage->chroma_matrix);
        const json & saturation = member(stage, "saturation");
        readArray(saturation, "luma", data.colour_stage->saturation_luma);
        readArray(saturation, "gain", data.colour_stage->saturation_gain);
    }
    if (root.contains("hue_sat_map"))
        data.hue_sat_map = readHueSatMap(root["hue_sat_map"]);
    return data;
}

color::ProfileId readId(const json & root)
{
    const json & version = member(root, "version");
    if (!version.is_number_integer() || version < 1 || version > std::numeric_limits<int32_t>::max())
        reject("\"version\" must be a whole number from 1");
    return {textOf(root, "name"), version.get<int32_t>()};
}

std::vector<std::string> readCameras(const json & root)
{
    std::vector<std::string> cameras;
    const json & list = member(root, "cameras");
    if (list.is_array())
        for (const json & camera : list)
            if (camera.is_string())
                cameras.push_back(camera.get<std::string>());
    if (cameras.empty() || cameras.size() != list.size())
        reject("\"cameras\" must be a list of model names");
    return cameras;
}

bool readDefault(const json & root)
{
    if (!root.contains("default"))
        return false;
    if (!root["default"].is_boolean())
        reject("\"default\" must be true or false");
    return root["default"].get<bool>();
}

Profile readProfile(const fs::path & path)
{
    Profile profile;
    try
    {
        profile.content = json::parse(readText(path));
    }
    catch (const json::exception &)
    {
        reject("this is not a valid JSON file");
    }
    const json & root = profile.content;
    profile.info.id = readId(root);
    profile.info.label = root.contains("label") ? textOf(root, "label") : profile.info.id.name;
    profile.info.camera_default = readDefault(root);
    profile.cameras = readCameras(root);
    profile.look = readLook(root);
    profile.info.picture_style = profile.look.picture_style;
    profile.info.provisional = profile.look.provisional;
    if (const auto checked = color::makeCameraLookProfile(profile.look, {}); !checked)
        reject(checked.error());
    return profile;
}

std::vector<fs::path> profilePaths(const fs::path & path)
{
    if (!fs::is_directory(path))
        return {path};
    std::vector<fs::path> files;
    for (const fs::directory_entry & entry : fs::directory_iterator(path))
        if (entry.path().extension() == ".json")
            files.push_back(entry.path());
    std::ranges::sort(files);
    return files;
}

void addProfile(std::vector<Profile> & profiles, Profile profile)
{
    const auto same = std::ranges::find(profiles, profile.info.id, [](const Profile & p) { return p.info.id; });
    if (same == profiles.end())
        profiles.push_back(std::move(profile));
    else if (same->content != profile.content)
        reject("another profile is already named " + color::toString(profile.info.id));
}
}

ProfileFiles readProfileFiles(std::span<const fs::path> paths)
{
    std::vector<Profile> profiles;
    ProfileFiles result;
    for (const fs::path & path : paths)
    {
        const auto files = guarded(path, [&] { return profilePaths(path); });
        if (!files)
        {
            result.problems.push_back(files.error().message);
            continue;
        }
        for (const fs::path & file : *files)
            if (const auto added = guarded(file, [&] { addProfile(profiles, readProfile(file)); }); !added)
                result.problems.push_back(added.error().message);
    }
    result.store = std::make_shared<Store>(std::move(profiles));
    return result;
}
}
