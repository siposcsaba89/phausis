#include "mcp/line_reader.h"

#include <utility>
#include <model/append.h>

namespace mcp
{
std::vector<Line> LineReader::add(std::string_view data)
{
    std::vector<Line> lines;
    while (!data.empty())
    {
        const size_t end = data.find('\n');
        const std::string_view part = data.substr(0, end);
        if (m_line.text.size() + part.size() > MAX_LENGTH)
            m_line = {{}, true};
        if (!m_line.too_long)
            m_line.text += part;
        if (end == std::string_view::npos)
            break;
        model::append(lines, finish());
        data.remove_prefix(end + 1);
    }
    return lines;
}

std::vector<Line> LineReader::finish()
{
    Line line = std::exchange(m_line, {});
    if (line.text.ends_with('\r'))
        line.text.pop_back();
    if (line.text.empty() && !line.too_long)
        return {};
    return {std::move(line)};
}
}
