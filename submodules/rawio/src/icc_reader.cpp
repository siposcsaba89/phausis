#include "rawio/icc_reader.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <vector>
#include "icc_profile.h"

namespace rawio
{
namespace
{
const size_t HEADER_SIZE = 128;
const size_t TAG_SIZE = 12;
const uint32_t MAX_TAGS = 1000;
const int CODES = 1 << 14;
const size_t PARAMETER_COUNTS[] = {1, 3, 4, 5, 7};

class IccData
{
public:
    explicit IccData(std::span<const uint8_t> data) : m_data(data) {}

    bool has(size_t at, std::string_view text) const
    {
        const auto part = bytes(at, text.size());
        return part.size() == text.size() && std::ranges::equal(part, text, {}, {}, [](char c) { return uint8_t(c); });
    }
    /// 0 behind the end.
    uint32_t number(size_t at, size_t size) const
    {
        uint32_t result = 0;
        for (const uint8_t byte : bytes(at, size))
            result = result << 8 | byte;
        return result;
    }
    float fixed(size_t at) const { return float(int32_t(number(at, 4))) / 65536.0f; }
    std::span<const uint8_t> bytes(size_t at, size_t size) const
    {
        return at > m_data.size() || size > m_data.size() - at ? std::span<const uint8_t>() : m_data.subspan(at, size);
    }
    std::optional<IccData> tag(std::string_view name) const
    {
        const uint32_t count = std::min(number(HEADER_SIZE, 4), MAX_TAGS);
        for (uint32_t i = 0; i < count; ++i)
            if (const size_t entry = HEADER_SIZE + 4 + i * TAG_SIZE; has(entry, name))
            {
                const auto part = bytes(number(entry + 4, 4), number(entry + 8, 4));
                return part.empty() ? std::nullopt : std::optional(IccData(part));
            }
        return std::nullopt;
    }
private:
    std::span<const uint8_t> m_data;
};

template <typename Function>
std::array<float, 256> sampled(Function function)
{
    std::array<float, 256> result;
    for (size_t i = 0; i < result.size(); ++i)
        result[i] = std::clamp(float(function(float(i) / 255.0f)), 0.0f, 1.0f);
    return result;
}

std::optional<std::array<float, 256>> parseCurve(const IccData & data)
{
    if (data.has(0, "curv"))
    {
        const size_t count = data.number(8, 4);
        if (count == 0)
            return sampled([](float value) { return value; });
        if (count == 1)
            return sampled([gamma = float(data.number(12, 2)) / 256.0f](float value) { return std::pow(value, gamma); });
        if (count > 65536 || data.bytes(12, count * 2).empty())
            return std::nullopt;
        return sampled([&](float value) {
            const float place = value * float(count - 1);
            const size_t before = std::min(size_t(place), count - 2);
            const float low = float(data.number(12 + before * 2, 2)), high = float(data.number(14 + before * 2, 2));
            return (low + (high - low) * (place - float(before))) / 65535.0f;
        });
    }
    const uint32_t type = data.number(8, 2);
    if (!data.has(0, "para") || type >= std::size(PARAMETER_COUNTS) || data.bytes(12, PARAMETER_COUNTS[type] * 4).empty())
        return std::nullopt;
    std::array<float, 7> p{};
    for (size_t i = 0; i < PARAMETER_COUNTS[type]; ++i)
        p[i] = data.fixed(12 + i * 4);
    const auto [g, a, b, c, d, e, f] = p;
    const auto power = [=](float value) { return std::pow(std::max(0.0f, a * value + b), g); };
    switch (type)
    {
    case 0: return sampled([=](float value) { return std::pow(value, g); });
    case 1: return sampled([=](float value) { return a * value + b >= 0.0f ? power(value) : 0.0f; });
    case 2: return sampled([=](float value) { return (a * value + b >= 0.0f ? power(value) : 0.0f) + c; });
    case 3: return sampled([=](float value) { return value >= d ? power(value) : c * value; });
    default: return sampled([=](float value) { return value >= d ? power(value) + e : c * value + f; });
    }
}

const std::vector<uint8_t> & encoding()
{
    static const std::vector<uint8_t> codes = [] {
        std::vector<uint8_t> result(CODES + 1);
        for (int i = 0; i <= CODES; ++i)
        {
            const double linear = double(i) / CODES;
            const double value = linear <= 0.0031308 ? linear * 12.92 : 1.055 * std::pow(linear, 1.0 / 2.4) - 0.055;
            result[size_t(i)] = uint8_t(std::lround(value * 255.0));
        }
        return result;
    }();
    return codes;
}

uint8_t encoded(float linear)
{
    return encoding()[size_t(std::clamp(linear, 0.0f, 1.0f) * CODES + 0.5f)];
}

const Eigen::Matrix3f & fromXyzToSrgb()
{
    static const Eigen::Matrix3f matrix = parseRgbProfile(srgbProfile())->to_xyz.inverse();
    return matrix;
}
}

bool isSrgb(const RgbProfile & profile)
{
    const Eigen::Matrix3f to_srgb = fromXyzToSrgb() * profile.to_xyz;
    if ((to_srgb - Eigen::Matrix3f::Identity()).cwiseAbs().maxCoeff() > 0.005f)
        return false;
    for (const auto & curve : profile.to_linear)
        for (size_t i = 0; i < curve.size(); ++i)
            if (std::abs(int(encoded(curve[i])) - int(i)) > 1)
                return false;
    return true;
}

std::optional<RgbProfile> parseRgbProfile(std::span<const uint8_t> icc)
{
    const IccData data(icc);
    if (!data.has(16, "RGB XYZ ") || !data.has(36, "acsp"))
        return std::nullopt;
    RgbProfile profile;
    static constexpr std::string_view COLOURS[] = {"rXYZ", "gXYZ", "bXYZ"}, CURVES[] = {"rTRC", "gTRC", "bTRC"};
    for (int i = 0; i < 3; ++i)
    {
        const auto colour = data.tag(COLOURS[i]), curve = data.tag(CURVES[i]);
        const auto values = curve ? parseCurve(*curve) : std::nullopt;
        if (!colour || !colour->has(0, "XYZ ") || !values)
            return std::nullopt;
        profile.to_linear[size_t(i)] = *values;
        profile.to_xyz.col(i) = Eigen::Vector3f(colour->fixed(8), colour->fixed(12), colour->fixed(16));
    }
    return std::abs(profile.to_xyz.determinant()) > 1e-4f ? std::optional(profile) : std::nullopt;
}

RgbProfile adobeRgb()
{
    RgbProfile profile;
    profile.to_linear.fill(sampled([](float value) { return std::pow(value, 563.0f / 256.0f); }));
    profile.to_xyz << 0.60974f, 0.20528f, 0.14919f,
        0.31111f, 0.62567f, 0.06322f,
        0.01947f, 0.06087f, 0.74457f;
    return profile;
}

void convertToSrgb(model::Image & image, const RgbProfile & profile)
{
    if (isSrgb(profile))
        return;
    const Eigen::Matrix3f to_srgb = fromXyzToSrgb() * profile.to_xyz;
    const auto & [red, green, blue] = profile.to_linear;
    for (size_t i = 0; i + 2 < image.pixels.size(); i += 3)
    {
        std::byte * pixel = image.pixels.data() + i;
        const Eigen::Vector3f colour = to_srgb *
            Eigen::Vector3f(red[size_t(pixel[0])], green[size_t(pixel[1])], blue[size_t(pixel[2])]);
        for (int c = 0; c < 3; ++c)
            pixel[c] = std::byte(encoded(colour[c]));
    }
}
}
