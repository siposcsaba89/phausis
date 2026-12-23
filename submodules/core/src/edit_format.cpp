#include "edit_format.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <utility>
#include <nlohmann/json.hpp>
#include "core/edit_rules.h"

namespace core
{
namespace
{
using Json = nlohmann::ordered_json;

const std::array<std::pair<Actor, std::string_view>, 3> ACTORS = {{
    {Actor::Program, "program"},
    {Actor::User, "user"},
    {Actor::Ai, "ai"},
}};

void require(bool condition, const std::string & message)
{
    if (!condition)
        throw std::runtime_error(message);
}

std::string dump(const Json & json)
{
    return json.dump(-1, ' ', false, Json::error_handler_t::replace);
}

std::string toText(float value)
{
    require(std::isfinite(value), "a number that is not finite cannot be saved");
    const auto shortest = [](auto number) {
        std::array<char, 64> text;
        return std::string(text.data(), std::to_chars(text.data(), text.data() + text.size(), number).ptr);
    };
    std::string text = shortest(value);
    double read = 0.0;
    std::from_chars(text.data(), text.data() + text.size(), read);
    if (static_cast<float>(read) != value)
        text = shortest(static_cast<double>(value));
    return text.find_first_of(".e") == std::string::npos ? text + ".0" : text;
}

float toFloat(const Json & json)
{
    require(json.is_number(), "a number is expected");
    const float value = static_cast<float>(json.get<double>());
    require(std::isfinite(value), "a number is too large");
    return value;
}

uint64_t fromHex(const std::string & text)
{
    uint64_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, 16);
    require(error == std::errc() && end == text.data() + text.size(), "a hexadecimal number is expected");
    return value;
}

std::string unknownFields(Json object, std::initializer_list<const char *> known)
{
    for (const char * name : known)
        object.erase(name);
    return object.empty() ? std::string() : dump(object);
}

/// Writes numbers itself, because the library does not always find the shortest text.
class ObjectText
{
public:
    void add(std::string_view name, std::string_view json)
    {
        m_fields += std::format("{}{}:{}", m_fields.empty() ? "" : ",", dump(name), json);
    }
    void addUnknown(const std::string & fields)
    {
        if (!fields.empty())
            m_fields += (m_fields.empty() ? "" : ",") + fields.substr(1, fields.size() - 2);
    }
    std::string text() const
    {
        return "{" + m_fields + "}";
    }
private:
    std::string m_fields;
};

std::string toText(const model::EditState & state, const std::string & unknown_fields)
{
    ObjectText text;
    text.add("process_version", std::to_string(state.process_version));
    text.add("profile", dump(color::toString(state.profile)));
    text.add("white_balance_mode", dump(state.white_balance.custom ? CUSTOM : AS_SHOT));
    if (const auto & custom = state.white_balance.custom)
    {
        text.add("temperature", toText(custom->temperature));
        text.add("tint", toText(custom->tint));
    }
    text.add("exposure", toText(state.tone.exposure));
    text.add("shadows", toText(state.tone.shadows));
    std::string curve;
    for (const Eigen::Vector2f & point : state.tone.curve.points)
        curve += std::format("{}[{},{}]", curve.empty() ? "" : ",", toText(point.x()), toText(point.y()));
    text.add("tone_curve", "[" + curve + "]");
    text.addUnknown(unknown_fields);
    return text.text();
}

model::EditState toState(const Json & json)
{
    model::EditState state;
    if (json.contains("process_version"))
    {
        require(json["process_version"].is_number_integer(), "process_version must be a whole number");
        state.process_version = json["process_version"].get<int32_t>();
    }
    const auto profile = color::parseProfileId(json.at("profile").get<std::string>());
    require(profile.has_value(), profile ? "" : profile.error());
    state.profile = *profile;
    const std::string mode = json.value("white_balance_mode", std::string(AS_SHOT));
    require(mode == AS_SHOT || mode == CUSTOM, "unknown white balance mode");
    if (mode == CUSTOM)
    {
        state.white_balance.custom.emplace(toFloat(json.at("temperature")), toFloat(json.at("tint")));
        require(state.white_balance.custom->temperature > 0.0f, "the temperature must be above 0");
    }
    if (json.contains("exposure"))
        state.tone.exposure = toFloat(json["exposure"]);
    if (json.contains("shadows"))
        state.tone.shadows = toFloat(json["shadows"]);
    if (json.contains("tone_curve"))
    {
        require(json["tone_curve"].is_array(), "tone_curve must be a list");
        color::ToneCurve curve;
        for (const Json & point : json["tone_curve"])
        {
            require(point.is_array() && point.size() == 2, "a curve point must have two numbers");
            curve.points.emplace_back(toFloat(point[0]), toFloat(point[1]));
        }
        auto checked = checkCurve(std::move(curve));
        require(checked.has_value(), checked ? "" : checked.error().message);
        state.tone.curve = std::move(*checked);
    }
    return state;
}

std::string toText(const HistoryEntry & entry)
{
    ObjectText text;
    text.add("label", dump(entry.label));
    text.add("actor", dump(std::ranges::find(ACTORS, entry.actor, [](const auto & a) { return a.first; })->second));
    if (entry.group != GroupId::None)
        text.add("group", dump(toHex(static_cast<uint64_t>(entry.group))));
    text.add("state", toText(*entry.state, entry.unknown_state_fields));
    text.addUnknown(entry.unknown_fields);
    return text.text();
}

HistoryEntry toEntry(const Json & json)
{
    HistoryEntry entry;
    entry.label = json.at("label").get<std::string>();
    const std::string name = json.at("actor").get<std::string>();
    const auto actor = std::ranges::find(ACTORS, name, [](const auto & a) { return a.second; });
    require(actor != ACTORS.end(), "unknown actor");
    entry.actor = actor->first;
    if (json.contains("group"))
        entry.group = GroupId(fromHex(json["group"].get<std::string>()));
    const Json & state = json.at("state");
    entry.state = std::make_shared<const model::EditState>(toState(state));
    entry.unknown_state_fields = unknownFields(state, {"process_version", "profile", "white_balance_mode",
        "temperature", "tint", "exposure", "shadows", "tone_curve"});
    entry.unknown_fields = unknownFields(json, {"label", "actor", "group", "state"});
    return entry;
}

SavedEdit toEdit(const Json & json)
{
    SavedEdit edit;
    require(json.at("history").is_array(), "history must be a list");
    for (const Json & entry : json["history"])
        edit.history.push_back(toEntry(entry));
    require(json.at("position").is_number_unsigned(), "position must be a whole number");
    edit.position = json["position"].get<size_t>();
    require(edit.position < edit.history.size(), "position is not in the history");
    edit.unknown_fields = unknownFields(json, {"format_version", "photo_name", "photo_size", "photo_hash", "replaces",
        "position", "history"});
    return edit;
}

std::optional<PhotoFingerprint> toFingerprint(const Json & json)
{
    if (!json.contains("photo_name"))
        return std::nullopt;
    require(json.at("photo_size").is_number_unsigned(), "photo_size must be a whole number");
    return PhotoFingerprint{json["photo_name"].get<std::string>(), json["photo_size"].get<uint64_t>(),
        fromHex(json.at("photo_hash").get<std::string>())};
}
}

std::string toText(const SavedEdit & edit, const std::optional<PhotoFingerprint> & fingerprint,
    std::optional<uint64_t> replaces)
{
    Json json;
    json["format_version"] = FORMAT_VERSION;
    if (fingerprint)
    {
        json["photo_name"] = fingerprint->name;
        json["photo_size"] = fingerprint->size;
        json["photo_hash"] = toHex(fingerprint->start_hash);
    }
    if (replaces)
        json["replaces"] = toHex(*replaces);
    json["position"] = edit.position;
    if (!edit.unknown_fields.empty())
        json.update(Json::parse(edit.unknown_fields));

    std::string text = "{\n";
    for (const auto & [name, value] : json.items())
        text += std::format("  {}: {},\n", dump(name), dump(value));
    text += "  \"history\": [";
    for (size_t i = 0; i < edit.history.size(); ++i)
        text += std::format("{}\n    {}", i == 0 ? "" : ",", toText(edit.history[i]));
    return text + "\n  ]\n}\n";
}

model::Result<ParsedEdit> parseEdit(std::string_view text)
{
    ParsedEdit result;
    try
    {
        const Json json = Json::parse(text);
        const Json & version = json.at("format_version");
        require(version.is_number_integer() && version >= 1, "format_version is not valid");
        result.newer = version > FORMAT_VERSION;
        result.fingerprint = toFingerprint(json);
        if (json.contains("replaces"))
            result.replaces = fromHex(json["replaces"].get<std::string>());
        result.edit = toEdit(json);
    }
    catch (const std::exception & error)
    {
        if (!result.newer)
            return std::unexpected(model::Error{model::ErrorCode::Corrupt, error.what()});
    }
    return result;
}

uint64_t hashOf(std::string_view data)
{
    uint64_t hash = 0xcbf29ce484222325u;
    for (const char c : data)
    {
        hash ^= static_cast<unsigned char>(c);
        hash *= 0x100000001b3u;
    }
    return hash;
}

std::string toHex(uint64_t value)
{
    return std::format("{:016x}", value);
}
}
