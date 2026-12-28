#include "rawio/lens_list.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iterator>
#include <string_view>
#include <utility>

namespace rawio
{
namespace
{
const double CROP_TOLERANCE = 1.02;
const double NO_NUMBER = -1.0;
const double FULL_FRAME_DIAGONAL = 43.27; /// in millimetres
const double LARGEST_COMPACT_CROP = 2.5;
const double SMALLEST_PITCH_OF_LARGE_SENSORS = 2.5; /// in micrometres
const double USUAL_DISTANCE = 1000.0; /// photos rarely tell the real one

struct Tag
{
    std::string_view name;
    std::string_view attributes;
    std::string_view text; /// up to the next tag
    bool is_end = false;
};

/// Goes through the tags of the simple XML that Lensfun writes: no CDATA, no namespaces.
class Tags
{
public:
    explicit Tags(std::string_view xml) : m_rest(xml) {}

    bool next(Tag & tag)
    {
        while (true)
        {
            const size_t start = m_rest.find('<');
            if (start == std::string_view::npos)
                return false;
            m_rest.remove_prefix(start + 1);
            if (m_rest.starts_with("!--"))
            {
                if (!skipBehind("-->"))
                    return false;
                continue;
            }
            const std::string_view inside = m_rest.substr(0, m_rest.find('>'));
            if (!skipBehind(">"))
                return false;
            if (inside.starts_with('?') || inside.starts_with('!'))
                continue;
            tag.is_end = inside.starts_with('/');
            const std::string_view content = inside.substr(tag.is_end ? 1 : 0);
            const size_t end = std::min(content.find_first_of(" \t\r\n/"), content.size());
            tag.name = content.substr(0, end);
            tag.attributes = content.substr(end);
            tag.text = m_rest.substr(0, m_rest.find('<'));
            return true;
        }
    }
private:
    bool skipBehind(std::string_view end)
    {
        const size_t place = m_rest.find(end);
        if (place == std::string_view::npos)
            return false;
        m_rest.remove_prefix(place + end.size());
        return true;
    }

    std::string_view m_rest;
};

std::string_view attribute(const Tag & tag, std::string_view name)
{
    std::string_view rest = tag.attributes;
    while (true)
    {
        const size_t equals = rest.find('=');
        const size_t open = rest.find_first_of("\"'", equals);
        if (equals == std::string_view::npos || open == std::string_view::npos)
            return {};
        const size_t close = rest.find(rest[open], open + 1);
        if (close == std::string_view::npos)
            return {};
        std::string_view key = rest.substr(0, equals);
        key.remove_prefix(std::min(key.find_first_not_of(" \t\r\n"), key.size()));
        key = key.substr(0, key.find_first_of(" \t\r\n"));
        if (key == name)
            return rest.substr(open + 1, close - open - 1);
        rest.remove_prefix(close + 1);
    }
}

double number(std::string_view text, double otherwise)
{
    text.remove_prefix(std::min(text.find_first_not_of(" \t\r\n"), text.size()));
    double value = 0.0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc() && std::isfinite(value) ? value : otherwise;
}

/// Such as "3:2" or "1.5".
double ratio(std::string_view text)
{
    const size_t colon = text.find(':');
    const double first = number(text, NO_NUMBER);
    const double second = colon == std::string_view::npos ? 1.0 : number(text.substr(colon + 1), NO_NUMBER);
    return first > 0.0 && second > 0.0 ? std::max(first / second, second / first) : 1.5;
}

/// The same for all ways to write a name: "Canon EF-S 18-55mm f/4.0-5.6" and "EF-S18-55mm f/4-5.6".
std::string plainName(std::string_view name, std::string_view maker)
{
    const auto plain = [](std::string_view text) {
        std::string result;
        for (size_t i = 0; i < text.size(); ++i)
        {
            const char c = text[i] >= 'A' && text[i] <= 'Z' ? char(text[i] - 'A' + 'a') : text[i];
            const bool is_digit = c >= '0' && c <= '9';
            const bool is_zero_behind_point = c == '.' && text.substr(i + 1).starts_with('0') &&
                (i + 2 >= text.size() || text[i + 2] < '0' || text[i + 2] > '9');
            if (is_zero_behind_point)
                ++i;
            else if ((c >= 'a' && c <= 'z') || is_digit || c == '.')
                result += c;
        }
        return result;
    };
    const std::string first_word = plain(maker.substr(0, maker.find(' ')));
    std::string result = plain(name);
    if (!first_word.empty() && result.size() > first_word.size() && result.starts_with(first_word))
        result.erase(0, first_word.size());
    return result;
}

/// Such as "18-55mm f/3.5-5.6", as Nikon cameras describe a lens. Different lenses share such a name.
bool hasOnlyNumbers(std::string_view plain_name)
{
    const size_t unit = plain_name.find("mmf");
    return unit != std::string_view::npos && plain_name.find_first_not_of("0123456789.") == unit &&
        plain_name.find_first_not_of("0123456789.", unit + 3) == std::string_view::npos;
}

std::optional<color::RadialScale> distortionScale(const Tag & tag)
{
    const auto term = [&](std::string_view name) { return number(attribute(tag, name), 0.0); };
    const std::string_view model = attribute(tag, "model");
    color::RadialScale scale;
    if (model == "ptlens")
    {
        const double a = term("a"), b = term("b"), c = term("c");
        scale.coefficients = {1.0 - a - b - c, c, b, a};
    }
    else if (model == "poly3")
        scale.coefficients = {1.0 - term("k1"), 0.0, term("k1")};
    else if (model == "poly5")
        scale.coefficients = {1.0, 0.0, term("k1"), 0.0, term("k2")};
    else
        return std::nullopt;
    return scale;
}

std::vector<color::RadialScale> fringeScales(const Tag & tag)
{
    const auto term = [&](std::string_view name, double usual) { return number(attribute(tag, name), usual); };
    const std::string_view model = attribute(tag, "model");
    if (model == "linear")
        return {{.coefficients = {term("kr", 1.0)}}, {.coefficients = {term("kb", 1.0)}}};
    if (model == "poly3")
        return {{.coefficients = {term("vr", 1.0), term("cr", 0.0), term("br", 0.0)}},
            {.coefficients = {term("vb", 1.0), term("cb", 0.0), term("bb", 0.0)}}};
    return {};
}

template <typename Setting>
std::vector<color::RadialScale> scalesAt(const std::vector<Setting> & settings, std::optional<double> focal_length)
{
    if (settings.size() == 1)
        return settings.front().scales;
    if (settings.empty() || !focal_length)
        return {};
    const auto next = std::ranges::lower_bound(settings, *focal_length, {}, &Setting::focal_length);
    if (next == settings.begin())
        return next->scales;
    const auto before = std::prev(next);
    if (next == settings.end())
        return before->scales;
    const double share = (*focal_length - before->focal_length) / (next->focal_length - before->focal_length);
    std::vector<color::RadialScale> result = before->scales;
    for (size_t i = 0; i < result.size(); ++i)
        for (size_t term = 0; term < result[i].coefficients.size(); ++term)
            result[i].coefficients[term] = std::lerp(result[i].coefficients[term], next->scales[i].coefficients[term], share);
    return result;
}
}

/// Weights all entries by their distance to these settings, as Lensfun does.
std::optional<color::RadialScale> LensList::Calibration::lightAt(double focal_length, double aperture) const
{
    double shortest = focal_length, longest = focal_length;
    const auto include = [&](const auto & settings) {
        for (const auto & setting : settings)
        {
            shortest = std::min(shortest, setting.focal_length);
            longest = std::max(longest, setting.focal_length);
        }
    };
    include(distortion);
    include(fringes);
    include(vignetting);
    const double range = longest > shortest ? longest - shortest : 1.0;

    color::RadialScale result{{}};
    double weights = 0.0, nearest = 1.0;
    for (const Shade & shade : vignetting)
    {
        const double difference = std::hypot((shade.focal_length - focal_length) / range, 4.0 / shade.aperture - 4.0 / aperture,
            0.1 / shade.distance - 0.1 / USUAL_DISTANCE);
        if (difference < 1e-4)
            return shade.light;
        nearest = std::min(nearest, difference);
        const double weight = std::pow(difference, -3.5);
        weights += weight;
        for (size_t i = 0; i < result.coefficients.size(); ++i)
            result.coefficients[i] += weight * shade.light.coefficients[i];
    }
    if (weights == 0.0 || nearest >= 1.0)
        return std::nullopt;
    for (double & coefficient : result.coefficients)
        coefficient /= weights;
    return result;
}

LensList::LensList(std::filesystem::path folder) : m_folder(std::move(folder)) {}

void LensList::prepare() const
{
    std::call_once(m_once, [this] { read(); });
}

model::LensInfo LensList::find(const model::Metadata & metadata, const Eigen::Vector2i & sensor_size) const
{
    prepare();
    model::LensInfo result;
    const auto camera = m_cameras.find(plainName(metadata.model, metadata.make));
    const std::string name = plainName(metadata.lens, metadata.make);
    if (camera == m_cameras.end() || name.empty() || hasOnlyNumbers(name))
        return result;

    const auto [first, last] = m_lenses.equal_range(name);
    const auto nearest = [&](auto Calibration::*settings) {
        const Calibration * best = nullptr;
        for (auto entry = first; entry != last; ++entry)
        {
            const Calibration & candidate = entry->second;
            if (!(candidate.*settings).empty() && candidate.crop_factor <= camera->second * CROP_TOLERANCE &&
                (!best || candidate.crop_factor > best->crop_factor))
                best = &candidate;
        }
        return best;
    };
    const auto unit = [&](const Calibration & calibration) {
        const double half_diagonal = sensor_size.cast<double>().norm() / 2.0;
        return half_diagonal * camera->second / calibration.crop_factor / std::hypot(1.0, calibration.aspect_ratio);
    };
    const std::optional<double> focal_length = metadata.focal_length;
    if (const Calibration * calibration = nearest(&Calibration::distortion))
        if (const auto scales = scalesAt(calibration->distortion, focal_length); scales.size() == 1)
        {
            result.distortion = color::fillFrame({.unit = unit(*calibration), .scale = scales[0]}, sensor_size);
            result.distortion_source = model::LensDataSource::LensList;
        }
    if (const Calibration * calibration = nearest(&Calibration::fringes))
        if (const auto scales = scalesAt(calibration->fringes, focal_length); scales.size() == 2)
        {
            result.fringes = color::Fringes{.unit = unit(*calibration), .red = scales[0], .blue = scales[1]};
            result.fringes_source = model::LensDataSource::LensList;
        }
    if (const Calibration * calibration = nearest(&Calibration::vignetting); calibration && focal_length && metadata.aperture)
        if (const auto light = calibration->lightAt(*focal_length, *metadata.aperture))
        {
            const double half_diagonal = sensor_size.cast<double>().norm() / 2.0;
            const color::Vignetting vignetting{.unit = half_diagonal * camera->second / calibration->crop_factor, .light = *light};
            if (vignetting.isUsable(sensor_size))
            {
                result.vignetting = vignetting;
                result.vignetting_source = model::LensDataSource::LensList;
            }
        }
    return result;
}

std::optional<float> LensList::pixelPitch(const model::Metadata & metadata, const Eigen::Vector2i & sensor_size) const
{
    prepare();
    const auto camera = m_cameras.find(plainName(metadata.model, metadata.make));
    if (camera == m_cameras.end() || sensor_size.minCoeff() <= 0)
        return std::nullopt;
    const double pitch = FULL_FRAME_DIAGONAL / camera->second / sensor_size.cast<double>().norm() * 1000.0;
    const bool is_of_several_shots = camera->second < LARGEST_COMPACT_CROP && pitch < SMALLEST_PITCH_OF_LARGE_SENSORS;
    if (is_of_several_shots)
        return std::nullopt;
    return float(std::round(pitch * 100.0) / 100.0);
}

void LensList::read() const
{
    std::error_code error;
    for (std::filesystem::directory_iterator file(m_folder, error), end; !error && file != end; file.increment(error))
        if (file->path().extension() == ".xml")
            readFile(file->path());
}

void LensList::readFile(const std::filesystem::path & file) const
{
    std::ifstream stream(file, std::ios::binary);
    const std::string xml(std::istreambuf_iterator<char>(stream), {});
    Tags tags(xml);
    std::string_view maker;
    std::vector<std::string_view> names;
    Calibration calibration;
    const auto add = [&](std::vector<Setting> & settings, const Tag & tag, std::vector<color::RadialScale> scales) {
        const double focal_length = number(attribute(tag, "focal"), NO_NUMBER);
        if (focal_length > 0.0 && !scales.empty())
            settings.push_back({focal_length, std::move(scales)});
    };
    for (Tag tag; tags.next(tag);)
    {
        const bool is_item = tag.name == "camera" || tag.name == "lens";
        if (!tag.is_end)
        {
            if (is_item)
            {
                maker = {};
                names.clear();
                calibration = {};
            }
            else if (tag.name == "maker" && maker.empty())
                maker = tag.text;
            else if (tag.name == "model")
                names.push_back(tag.text);
            else if (tag.name == "cropfactor")
                calibration.crop_factor = number(tag.text, NO_NUMBER);
            else if (tag.name == "aspect-ratio")
                calibration.aspect_ratio = ratio(tag.text);
            else if (tag.name == "distortion")
            {
                if (const auto scale = distortionScale(tag))
                    add(calibration.distortion, tag, {*scale});
            }
            else if (tag.name == "tca")
                add(calibration.fringes, tag, fringeScales(tag));
            else if (tag.name == "vignetting" && attribute(tag, "model") == "pa")
            {
                const auto value = [&](std::string_view name, double usual) { return number(attribute(tag, name), usual); };
                const Shade shade{value("focal", NO_NUMBER), value("aperture", NO_NUMBER), value("distance", USUAL_DISTANCE),
                    {{1.0, 0.0, value("k1", 0.0), 0.0, value("k2", 0.0), 0.0, value("k3", 0.0)}}};
                if (shade.focal_length > 0.0 && shade.aperture > 0.0 && shade.distance > 0.0)
                    calibration.vignetting.push_back(shade);
            }
            continue;
        }
        if (!is_item || calibration.crop_factor <= 0.0)
            continue;
        for (std::vector<Setting> * settings : {&calibration.distortion, &calibration.fringes})
        {
            std::ranges::stable_sort(*settings, {}, &Setting::focal_length);
            const auto same = std::ranges::unique(*settings, {}, &Setting::focal_length);
            settings->erase(same.begin(), same.end());
        }
        std::vector<std::string> plain;
        for (const std::string_view name : names)
            if (std::string text = plainName(name, maker); !text.empty() && !std::ranges::contains(plain, text))
                plain.push_back(std::move(text));
        for (const std::string & name : plain)
        {
            if (tag.name == "camera")
                m_cameras.emplace(name, calibration.crop_factor);
            else
                m_lenses.emplace(name, calibration);
        }
        names.clear();
        calibration.crop_factor = NO_NUMBER;
    }
}
}
