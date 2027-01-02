#include "edit_format.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <variant>
#include <nlohmann/json.hpp>
#include <model/tone.h>
#include "core/edit_rules.h"
#include "text.h"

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

const std::array<std::pair<Flag, std::string_view>, 3> FLAGS = {{
    {Flag::None, "none"},
    {Flag::Picked, "picked"},
    {Flag::Rejected, "rejected"},
}};

constexpr std::string_view LINEAR = "linear";
constexpr std::string_view RADIAL = "radial";

/// Edits that were saved before these settings existed keep their look.
const model::Detail BEFORE_DETAIL{model::NoiseReduction::Off, 0.0f, 0.0f, 0.0f, false};

const model::LensCorrections BEFORE_LENS_CORRECTIONS{false, false, false};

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
    std::array<char, 64> digits;
    char * end = std::to_chars(digits.data(), digits.data() + digits.size(), shortDouble(value)).ptr;
    const std::string text(digits.data(), end);
    return text.find_first_of(".e") == std::string::npos ? text + ".0" : text;
}

std::string toText(const color::ToneCurve & curve)
{
    std::string text;
    for (const Eigen::Vector2f & point : curve.points)
        text += std::format("{}[{},{}]", text.empty() ? "" : ",", toText(point.x()), toText(point.y()));
    return "[" + text + "]";
}

std::string toText(const color::Crop & crop)
{
    return std::format(R"({{"x":{},"y":{},"width":{},"height":{}}})", toText(crop.x), toText(crop.y), toText(crop.width),
        toText(crop.height));
}

std::string toText(const model::Spots & spots)
{
    std::string text;
    for (const model::Spot & spot : spots)
        text += std::format(R"({}{{"x":{},"y":{},"radius":{},"source_x":{},"source_y":{},"own_source":{}}})", text.empty() ? "" : ",",
            toText(spot.centre.x), toText(spot.centre.y), toText(spot.radius), toText(spot.source.x), toText(spot.source.y), spot.own_source);
    return "[" + text + "]";
}

std::string toText(const model::LocalAdjustments & adjustments)
{
    std::string text;
    for (const model::LocalAdjustment & adjustment : adjustments)
    {
        text += text.empty() ? "{" : ",{";
        if (const auto * linear = std::get_if<model::LinearShape>(&adjustment.shape))
            text += std::format(R"("shape":"{}","start_x":{},"start_y":{},"end_x":{},"end_y":{})", LINEAR, toText(linear->start.x),
                toText(linear->start.y), toText(linear->end.x), toText(linear->end.y));
        else
        {
            const auto & radial = std::get<model::RadialShape>(adjustment.shape);
            text += std::format(R"("shape":"{}","x":{},"y":{},"radius_x":{},"radius_y":{},"angle":{},"feather":{},"outside":{})", RADIAL,
                toText(radial.centre.x), toText(radial.centre.y), toText(radial.radius_x), toText(radial.radius_y), toText(radial.angle),
                toText(radial.feather), radial.outside);
        }
        for (const LocalSetting & setting : localSettings())
            text += std::format(R"(,"{}":{})", findParam(setting.param)->name, toText(adjustment.settings.*setting.field));
        text += "}";
    }
    return "[" + text + "]";
}

std::string toText(const model::ParamValue & value)
{
    return std::visit([]<typename T>(const T & v) {
        if constexpr (std::is_same_v<T, float> || std::is_same_v<T, color::ToneCurve> || std::is_same_v<T, color::Crop> ||
            std::is_same_v<T, model::Spots> || std::is_same_v<T, model::LocalAdjustments>)
            return toText(v);
        else
            return dump(v);
    }, value);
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
    for (const ParamInfo & info : paramList())
        if (const auto value = storedValue(state, info.id); value && *value != model::ParamValue(model::LocalAdjustments()))
            text.add(info.name, toText(*value));
    text.addUnknown(unknown_fields);
    return text.text();
}

bool isAllowed(model::ParamId id, std::string_view name)
{
    return std::ranges::contains(std::get<std::vector<std::string_view>>(findParam(id)->limits), name);
}

enum class Source
{
    Edit,
    NewerEdit, /// only for viewing, so gradients that this version cannot show are left out
    Preset
};

void requireUsable(const model::LocalAdjustments & adjustments)
{
    const auto checked = checkLocalAdjustments(adjustments);
    require(checked.has_value(), checked ? "" : checked.error().message);
}

model::LocalAdjustment toLocalAdjustment(const Json & item)
{
    const auto number = [&](std::string_view name) { return toFloat(item.at(name)); };
    const std::string shape = item.at("shape").get<std::string>();
    model::LocalAdjustment adjustment;
    if (shape == LINEAR)
        adjustment.shape = model::LinearShape{{number("start_x"), number("start_y")}, {number("end_x"), number("end_y")}};
    else if (shape == RADIAL)
        adjustment.shape = model::RadialShape{{number("x"), number("y")}, number("radius_x"), number("radius_y"), number("angle"),
            number("feather"), item.at("outside").get<bool>()};
    else
        throw std::runtime_error("unknown shape of a gradient");
    for (const LocalSetting & setting : localSettings())
        adjustment.settings.*setting.field = number(findParam(setting.param)->name);
    return adjustment;
}

model::LocalAdjustments toLocalAdjustments(const Json & json, Source source)
{
    require(json.is_array(), "the gradients must be a list");
    model::LocalAdjustments adjustments;
    for (const Json & item : json)
    {
        if (source == Source::NewerEdit && adjustments.size() == model::LocalAdjustment::MAX_COUNT)
            break;
        try
        {
            const model::LocalAdjustment adjustment = toLocalAdjustment(item);
            requireUsable({adjustment});
            adjustments.push_back(adjustment);
        }
        catch (const std::exception &)
        {
            if (source != Source::NewerEdit)
                throw;
        }
    }
    requireUsable(adjustments);
    return adjustments;
}

/// Fields that are missing in an edit have the meaning they had before they existed. In a preset they are only missing.
model::EditState toState(const Json & json, Source source)
{
    const bool is_preset = source == Source::Preset;
    using model::ParamId;
    const auto find = [&](ParamId id) {
        const auto it = json.find(findParam(id)->name);
        return it == json.end() ? nullptr : &*it;
    };
    model::EditState state;
    if (json.contains("process_version"))
    {
        require(json["process_version"].is_number_integer(), "process_version must be a whole number");
        state.process_version = json["process_version"].get<int32_t>();
    }
    const Json * profile = find(ParamId::profile);
    require(profile || is_preset, "the profile is missing");
    if (profile)
    {
        const auto profile_id = color::parseProfileId(profile->get<std::string>());
        require(profile_id.has_value(), profile_id ? "" : profile_id.error());
        state.profile = *profile_id;
    }
    const Json * mode_name = find(ParamId::white_balance_mode);
    const std::string mode = mode_name ? mode_name->get<std::string>() : std::string(AS_SHOT);
    require(mode == AS_SHOT || mode == CUSTOM, "unknown white balance mode");
    if (mode == CUSTOM)
    {
        const Json * temperature = find(ParamId::temperature), * tint = find(ParamId::tint);
        require(temperature && tint, "a custom white balance needs a temperature and a tint");
        state.white_balance.custom.emplace(toFloat(*temperature), toFloat(*tint));
        require(state.white_balance.custom->temperature > 0.0f, "the temperature must be above 0");
    }
    if (const Json * points = find(ParamId::tone_curve))
    {
        require(points->is_array(), "the tone curve must be a list");
        color::ToneCurve curve;
        for (const Json & point : *points)
        {
            require(point.is_array() && point.size() == 2, "a curve point must have two numbers");
            curve.points.emplace_back(toFloat(point[0]), toFloat(point[1]));
        }
        auto checked = checkCurve(std::move(curve));
        require(checked.has_value(), checked ? "" : checked.error().message);
        state.tone.curve = std::move(*checked);
    }
    if (const Json * reduction = find(ParamId::noise_reduction))
    {
        const std::string name = reduction->get<std::string>();
        require(isAllowed(ParamId::noise_reduction, name), "unknown noise reduction");
        state.detail.noise_reduction = toNoiseReduction(name);
        if (name == OFF)
            state.detail.brightness_noise = state.detail.colour_noise = 0.0f;
        else if (name == CUSTOM)
        {
            const Json * brightness = find(ParamId::brightness_noise), * colour = find(ParamId::colour_noise);
            require(brightness && colour, "a custom noise reduction needs both kinds of noise");
            state.detail.brightness_noise = toFloat(*brightness);
            state.detail.colour_noise = toFloat(*colour);
        }
    }
    else
        state.detail = BEFORE_DETAIL;
    state.detail.highlights = BEFORE_DETAIL.highlights;
    state.lens = BEFORE_LENS_CORRECTIONS;
    for (const ParamInfo & info : paramList())
        if (const Json * value = info.field ? find(info.id) : nullptr)
            info.field->write(state, info.type == ParamType::Switch ? model::ParamValue(value->get<bool>()) : toFloat(*value));
    if (!is_preset && !find(ParamId::blacks) && find(ParamId::shadows))
        state.tone.blacks = model::blacksFromOldShadows(std::exchange(state.tone.shadows, 0.0f));
    if (const Json * crop = find(ParamId::crop))
    {
        const auto checked = checkCrop({toFloat(crop->at("x")), toFloat(crop->at("y")), toFloat(crop->at("width")),
            toFloat(crop->at("height"))});
        require(checked.has_value(), checked ? "" : checked.error().message);
        state.framing.crop = *checked;
    }
    if (const Json * turn = find(ParamId::turn))
    {
        const std::string name = turn->get<std::string>();
        require(isAllowed(ParamId::turn, name), "unknown turn");
        state.framing.turn = std::stoi(name);
    }
    if (const Json * spots = find(ParamId::spots))
    {
        require(spots->is_array(), "the spots must be a list");
        for (const Json & spot : *spots)
            state.spots.push_back({{toFloat(spot.at("x")), toFloat(spot.at("y"))}, toFloat(spot.at("radius")),
                {toFloat(spot.at("source_x")), toFloat(spot.at("source_y"))}, spot.at("own_source").get<bool>()});
        const auto checked = checkSpots(state.spots);
        require(checked.has_value(), checked ? "" : checked.error().message);
    }
    if (const Json * adjustments = find(ParamId::local_adjustments))
        state.local_adjustments = toLocalAdjustments(*adjustments, source);
    return state;
}

std::string toText(const HistoryEntry & entry)
{
    ObjectText text;
    if (entry.action)
        text.add("action", dump(nameOf(*entry.action)));
    text.add("label", dump(entry.label));
    text.add("actor", dump(core::toText(entry.actor)));
    if (entry.group != GroupId::None)
        text.add("group", dump(toHex(static_cast<uint64_t>(entry.group))));
    text.add("state", toText(*entry.state, entry.unknown_state_fields));
    text.addUnknown(entry.unknown_fields);
    return text.text();
}

HistoryEntry toEntry(const Json & json, Source source)
{
    HistoryEntry entry;
    if (json.contains("action") && json["action"].is_string())
        entry.action = findAction(json["action"].get<std::string>());
    entry.label = json.at("label").get<std::string>();
    const std::string name = json.at("actor").get<std::string>();
    const auto actor = std::ranges::find(ACTORS, name, [](const auto & a) { return a.second; });
    require(actor != ACTORS.end(), "unknown actor");
    entry.actor = actor->first;
    if (json.contains("group"))
        entry.group = GroupId(fromHex(json["group"].get<std::string>()));
    const Json & state = json.at("state");
    entry.state = std::make_shared<const model::EditState>(toState(state, source));
    Json rest = state;
    for (const ParamInfo & info : paramList())
        rest.erase(info.name);
    entry.unknown_state_fields = unknownFields(std::move(rest), {"process_version"});
    rest = json;
    if (entry.action)
        rest.erase("action");
    entry.unknown_fields = unknownFields(std::move(rest), {"label", "actor", "group", "state"});
    return entry;
}

Mark toMark(const Json & json)
{
    Mark mark;
    if (json.contains("rating"))
    {
        require(json["rating"].is_number_unsigned() && json["rating"] <= Mark::MAX_RATING, "the rating is not valid");
        mark.rating = json["rating"].get<int>();
    }
    if (json.contains("flag"))
    {
        const std::string name = json["flag"].get<std::string>();
        const auto flag = std::ranges::find(FLAGS, name, [](const auto & f) { return f.second; });
        require(flag != FLAGS.end(), "unknown flag");
        mark.flag = flag->first;
    }
    return mark;
}

SavedEdit toEdit(const Json & json, Source source)
{
    SavedEdit edit;
    require(json.at("history").is_array(), "history must be a list");
    for (const Json & entry : json["history"])
        edit.history.push_back(toEntry(entry, source));
    require(!edit.history.empty() || json.contains("rating"), "the history is empty");
    require(json.at("position").is_number_unsigned(), "position must be a whole number");
    edit.position = json["position"].get<size_t>();
    require(edit.position < std::max<size_t>(edit.history.size(), 1), "position is not in the history");
    edit.mark = toMark(json);
    edit.unknown_fields = unknownFields(json, {"format_version", "photo_name", "photo_size", "photo_hash", "replaces",
        "rating", "flag", "position", "history"});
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
    const bool has_gradients = std::ranges::any_of(edit.history, [](const HistoryEntry & entry) { return !entry.state->local_adjustments.empty(); });
    json["format_version"] = has_gradients ? FORMAT_VERSION : 1;
    if (fingerprint)
    {
        json["photo_name"] = fingerprint->name;
        json["photo_size"] = fingerprint->size;
        json["photo_hash"] = toHex(fingerprint->start_hash);
    }
    if (replaces)
        json["replaces"] = toHex(*replaces);
    if (edit.mark.rating != 0 || edit.history.empty())
        json["rating"] = edit.mark.rating;
    if (edit.mark.flag != Flag::None)
        json["flag"] = toText(edit.mark.flag);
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
        result.edit = toEdit(json, result.newer ? Source::NewerEdit : Source::Edit);
    }
    catch (const std::exception & error)
    {
        if (!result.newer)
            return std::unexpected(model::Error{model::ErrorCode::Corrupt, error.what()});
    }
    return result;
}

std::string toText(const CopiedSettings & preset)
{
    using enum model::ParamId;
    const auto has = [&](model::ParamId id) {
        for (const auto & whole : {std::set{white_balance_mode, temperature, tint}, std::set{noise_reduction, brightness_noise, colour_noise}})
            if (whole.contains(id))
                return std::ranges::any_of(whole, [&](model::ParamId part) { return preset.settings.contains(part); });
        return preset.settings.contains(id);
    };
    std::string text = std::format("{{\n  \"format_version\": {},\n", PRESET_FORMAT_VERSION);
    if (has(profile))
        text += std::format("  \"camera_make\": {},\n  \"camera_model\": {},\n", dump(preset.make), dump(preset.model));
    text += "  \"settings\": {";
    bool is_first = true;
    for (const ParamInfo & info : paramList())
        if (const auto value = has(info.id) ? storedValue(*preset.state, info.id) : std::nullopt)
        {
            text += std::format("{}\n    {}: {}", is_first ? "" : ",", dump(info.name), toText(*value));
            is_first = false;
        }
    return text + "\n  }\n}\n";
}

model::Result<CopiedSettings> parsePreset(std::string_view text)
{
    try
    {
        const Json json = Json::parse(text);
        const Json & version = json.at("format_version");
        require(version.is_number_integer() && version >= 1, "format_version is not valid");
        if (version > PRESET_FORMAT_VERSION)
            return std::unexpected(model::Error{model::ErrorCode::Unsupported, "a newer version has saved this preset"});
        const Json & settings = json.at("settings");
        require(settings.is_object(), "settings must be an object");
        CopiedSettings preset;
        preset.state = std::make_shared<const model::EditState>(toState(settings, Source::Preset));
        preset.make = json.value("camera_make", "");
        preset.model = json.value("camera_model", "");
        for (const ParamInfo & info : paramList())
        {
            if (!settings.contains(info.name) || info.id == model::ParamId::spots || info.id == model::ParamId::local_adjustments)
                continue;
            preset.settings.insert(info.id);
            // a white balance taken from a photo can be outside its range
            const auto * range = info.default_rule == DefaultRule::AsShot ? nullptr : std::get_if<NumberRange>(&info.limits);
            const auto value = storedValue(*preset.state, info.id);
            require(value.has_value(), std::format("{} needs another mode", info.name));
            if (range)
                require(std::get<float>(*value) >= range->min && std::get<float>(*value) <= range->max,
                    std::format("{} is outside its range", info.name));
        }
        require(!preset.settings.empty(), "there is no setting this version knows");
        return preset;
    }
    catch (const std::exception & error)
    {
        return std::unexpected(model::Error{model::ErrorCode::Corrupt, error.what()});
    }
}

std::string_view toText(Actor actor)
{
    return std::ranges::find(ACTORS, actor, &std::pair<Actor, std::string_view>::first)->second;
}

std::string_view toText(Flag flag)
{
    return std::ranges::find(FLAGS, flag, &std::pair<Flag, std::string_view>::first)->second;
}

uint64_t hashOf(std::string_view data, uint64_t start)
{
    uint64_t hash = start;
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
