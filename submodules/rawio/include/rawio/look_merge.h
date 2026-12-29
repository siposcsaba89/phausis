#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace rawio
{
struct LookTexts
{
    std::vector<std::string> looks;
    std::optional<std::string> choices;
};

struct LookMerge
{
    struct NewLook
    {
        std::string file_name; /// without the extension. It can be taken
        std::string text;
        bool is_renamed = false;
    };

    std::vector<NewLook> looks;
    std::optional<std::string> choices; /// empty when they stay as they are
    size_t same = 0;
    size_t unusable = 0;
};

/// What adds the looks of a backup to the own ones. The own looks, choices and names all stay.
LookMerge planLookMerge(const LookTexts & own, const LookTexts & backup);
}
