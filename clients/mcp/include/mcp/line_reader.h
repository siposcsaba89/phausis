#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace mcp
{
struct Line
{
    std::string text;
    bool too_long = false; /// then the text is empty
};

/// Divides the input into lines and never keeps more than the longest allowed one.
class LineReader
{
public:
    static constexpr size_t MAX_LENGTH = 1 << 20;

    std::vector<Line> add(std::string_view data);
    /// What came after the last line end.
    std::vector<Line> finish();
private:
    Line m_line;
};
}
