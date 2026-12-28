#include <logic/insertions.h>

#include <log/log.h>

namespace desktop
{
std::optional<std::string> insertFiles(std::string text,
    const std::function<std::optional<std::string>(const std::string & file)> & read)
{
    constexpr std::string_view START = "<insert file=\"", END = "\"/>";
    for (size_t place = text.find(START); place != std::string::npos; place = text.find(START, place))
    {
        const size_t name = place + START.size();
        const size_t end = text.find(END, name);
        const std::optional<std::string> part = end != std::string::npos ? read(text.substr(name, end - name)) : std::nullopt;
        if (!part)
        {
            logging::error("A part of the window is missing: {}", text.substr(place, 80));
            return std::nullopt;
        }
        text.replace(place, end + END.size() - place, *part);
    }
    return text;
}
}
