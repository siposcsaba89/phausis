#include "look_reader.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <span>
#include <utility>
#include <color/look_check.h>
#include "failure.h"

namespace fs = std::filesystem;
using nlohmann::json;

namespace rawio
{
namespace
{
const uint32_t MAX_DIVISIONS = 1024;
const int MATRIX_DEPTH = 2;
const size_t MAX_FILE_SIZE = 1 << 20;
const int MAX_DEPTH = 8;
const size_t MAX_NAME = 160;
const size_t MAX_MODEL = 64;
const size_t MAX_STYLE = 64;
const size_t MAX_CAMERAS = 32;

std::string readText(const model::OpenFile & open, const fs::path & path)
{
    const auto file = openForReading(open, path);
    if (file->size() > MAX_FILE_SIZE)
        reject("the file is too large");
    std::string text(size_t(file->size()), '\0');
    text.resize(readPiece(*file, 0, std::as_writable_bytes(std::span(text))));
    return text;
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
        data.picture_style = textOf(root, "picture_style", MAX_STYLE);
    data.provisional = !root.contains("quality") || textOf(root, "quality", MAX_STYLE) != "good";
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
    if (cameras.size() > MAX_CAMERAS)
        reject("\"cameras\" has too many names");
    for (const std::string & camera : cameras)
        checkText(camera, "cameras", MAX_MODEL);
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
}

void reject(const std::string & message)
{
    throw Failure(model::ErrorCode::InvalidValue, message);
}

json readSmallJson(const model::OpenFile & open, const fs::path & path)
{
    return parseSmallJson(readText(open, path));
}

json parseSmallJson(std::string_view text)
{
    if (text.size() > MAX_FILE_SIZE)
        reject("the file is too large");
    try
    {
        return json::parse(text, [](int depth, json::parse_event_t, const json &) {
            if (depth > MAX_DEPTH)
                reject("the file is nested too deeply");
            return true;
        });
    }
    catch (const json::exception &)
    {
        reject("this is not a valid JSON file");
    }
}

const json & member(const json & object, const char * name)
{
    if (!object.is_object() || !object.contains(name))
        reject(std::string("\"") + name + "\" is missing");
    return object[name];
}

void checkText(std::string_view text, const char * name, size_t max_characters)
{
    const auto characters = std::ranges::count_if(text, [](unsigned char c) { return (c & 0xC0) != 0x80; });
    if (text.empty() || size_t(characters) > max_characters)
        reject(std::format("\"{}\" must have 1 to {} characters", name, max_characters));
    if (std::ranges::any_of(text, [](unsigned char c) { return c < 0x20 || c == 0x7F; }))
        reject(std::format("\"{}\" has control characters", name));
}

std::string textOf(const json & object, const char * name, size_t max_characters)
{
    const json & value = member(object, name);
    if (!value.is_string())
        reject(std::string("\"") + name + "\" must be a text");
    checkText(value.get_ref<const std::string &>(), name, max_characters);
    return value.get<std::string>();
}

color::ProfileId readId(const json & root)
{
    const json & version = member(root, "version");
    if (!version.is_number_integer() || version < 1 || version > std::numeric_limits<int32_t>::max())
        reject("\"version\" must be a whole number from 1");
    return {textOf(root, "name", MAX_NAME), version.get<int32_t>()};
}

LookFile parseLook(json content)
{
    LookFile file;
    file.info.id = readId(content);
    file.info.label = content.contains("label") ? textOf(content, "label", MAX_LOOK_LABEL) : file.info.id.name;
    file.info.camera_default = readDefault(content);
    file.cameras = readCameras(content);
    file.look = readLook(content);
    file.info.picture_style = file.look.picture_style;
    file.info.provisional = file.look.provisional;
    if (const auto built = color::makeCameraLookProfile(file.look, {}); !built)
        reject(built.error());
    if (const auto checked = color::checkLook(file.look); !checked)
        reject(checked.error());
    file.content = std::move(content);
    return file;
}
}
