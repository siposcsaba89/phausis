#include "look_writer.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <random>
#include <span>
#include <string_view>
#include <vector>
#include "failure.h"
#include "file_writer.h"

namespace fs = std::filesystem;
using nlohmann::json;

namespace rawio
{
namespace
{
const size_t RANDOM_DIGITS = 8;
const size_t MAX_FILE_NAME = 150;
const int MAX_NAMESAKES = 99;

double rounded(float value, int digits)
{
    const double scale = std::pow(10.0, digits);
    return std::round(double(value) * scale) / scale;
}

json rounded(std::span<const float> values, int digits)
{
    json result = json::array();
    for (const float value : values)
        result.push_back(rounded(value, digits));
    return result;
}

json matrixContent(const Eigen::Matrix3f & matrix)
{
    json rows = json::array();
    for (int row = 0; row < 3; ++row)
        rows.push_back({rounded(matrix(row, 0), 5), rounded(matrix(row, 1), 5), rounded(matrix(row, 2), 5)});
    return rows;
}

json stageContent(const color::CameraLookData::ColourStage & stage)
{
    return {{"luma_weights", rounded(stage.luma_weights, 5)}, {"chroma_matrix_cb_cr", rounded(stage.chroma_matrix, 5)},
        {"saturation", {{"luma", rounded(stage.saturation_luma, 5)}, {"gain", rounded(stage.saturation_gain, 5)}}}};
}

json sharedFields(const json & content, std::span<const char * const> names)
{
    json result = json::object();
    for (const char * name : names)
        if (content.contains(name))
            result[name] = content[name];
    return result;
}

}

std::string lookFileName(const color::ProfileId & id)
{
    std::string name = id.name;
    std::ranges::replace_if(name, [](unsigned char c) { return !std::isalnum(c) && c != ' ' && c != '-' && c != '#'; }, '_');
    name.erase(0, name.size() - std::min(name.size(), MAX_FILE_NAME));
    return id.version == 1 ? name : std::format("{} v{}", name, id.version);
}

std::string withRandomEnding(const std::string & name)
{
    std::random_device random;
    return std::format("{} #{:08x}", name, random());
}

bool hasRandomEnding(const std::string & name)
{
    if (name.size() < RANDOM_DIGITS + 3)
        return false;
    const std::string_view ending = std::string_view(name).substr(name.size() - RANDOM_DIGITS - 2);
    return ending.starts_with(" #") && ending.find_first_not_of("0123456789abcdef", 2) == ending.npos;
}

std::string withoutRandomEnding(const std::string & name)
{
    return hasRandomEnding(name) ? name.substr(0, name.size() - RANDOM_DIGITS - 2) : name;
}

json withoutLabel(json content)
{
    content.erase("label");
    return content;
}

bool haveSameContent(json a, json b)
{
    a.erase("name");
    b.erase("name");
    return withoutLabel(std::move(a)) == withoutLabel(std::move(b));
}

json lookContent(const model::NewLook & look)
{
    const std::string style = look.look.picture_style.value_or("");
    json content{{"name", withRandomEnding(look.cameras.at(0) + (style.empty() ? "" : " " + style))}, {"version", 1},
        {"label", !look.label.empty() ? look.label : style.empty() ? "My look" : "My look: " + style}, {"cameras", look.cameras},
        {"variant", look.look.colour_stage ? "matrix_stage" : "matrix"}, {"scenes", look.scenes},
        {"unseen_scene_dE76", rounded(look.error, 2)}, {"quality", look.look.provisional ? "provisional" : "good"},
        {"matrix_cam_wb_to_srgb", matrixContent(look.look.camera_to_srgb)},
        {"tone_curve", {{"x", rounded(look.look.curve_x, 7)}, {"y", rounded(look.look.curve_y, 6)}}},
        {"fitted_from", json::array({{{"source", "photos of the owner of this look"}, {"scenes", look.scenes}}})}};
    if (!style.empty())
        content["picture_style"] = style;
    if (look.look.colour_stage)
        content["colour_stage"] = stageContent(*look.look.colour_stage);
    return content;
}

json sharedContent(const json & content)
{
    static constexpr const char * FIELDS[]{"name", "version", "label", "cameras", "variant", "scenes", "unseen_scene_dE76",
        "quality", "picture_style", "matrix_cam_wb_to_srgb", "tone_curve", "colour_stage", "hue_sat_map", "licence"};
    static constexpr const char * CREDITS[]{"author", "source", "licence", "scenes"};
    json result = sharedFields(content, FIELDS);
    if (content.contains("fitted_from") && content["fitted_from"].is_array())
        for (const json & origin : content["fitted_from"])
            result["fitted_from"].push_back(sharedFields(origin, CREDITS));
    return result;
}

fs::path writeNewLook(const model::SaveFile & save, const fs::path & folder, const LookFile & look)
{
    const std::string text = look.content.dump(2) + "\n";
    const std::string name = lookFileName(look.info.id);
    for (int i = 1;; ++i)
        try
        {
            const fs::path file = folder / (i == 1 ? name + ".json" : std::format("{} ({}).json", name, i));
            writeFile(save, file, std::as_bytes(std::span(text)), model::ExistingFile::Keep);
            return file;
        }
        catch (const Failure & failure)
        {
            if (failure.code() != model::ErrorCode::AlreadyExists || i == MAX_NAMESAKES)
                throw;
        }
}
}
