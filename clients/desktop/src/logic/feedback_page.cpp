#include <logic/feedback_page.h>

#include <format>

namespace desktop
{
namespace
{
constexpr std::string_view SITE = "https://siposcsaba89.github.io/phausis-releases/";
constexpr std::string_view UNRESERVED = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-._~";

std::string encoded(std::string_view text)
{
    std::string result;
    for (const char c : text)
        if (UNRESERVED.contains(c))
            result += c;
        else
            result += std::format("%{:02X}", static_cast<unsigned char>(c));
    return result;
}
}

std::string describeForFeedback(std::span<const std::string> facts)
{
    std::string result;
    for (const std::string_view start : {"Windows: ", "System: ", "Graphics, chosen: "})
        for (const std::string & fact : facts)
            if (fact.starts_with(start))
            {
                const std::string_view known = start == "Windows: " ? std::string_view(fact) : std::string_view(fact).substr(start.size());
                result += (result.empty() ? "" : "; ") + std::string(known.substr(0, known.find(';')));
                break;
            }
    return result;
}

std::string feedbackPage(std::string_view language, std::string_view version, std::string_view computer)
{
    return std::format("{}feedback{}.html#version={}&computer={}", SITE, language == "hu" ? "-hu" : "", encoded(version), encoded(computer));
}
}
