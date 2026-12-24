#include "logic/photo_formats.h"

#include <core/edit_files.h>

namespace desktop
{
std::string rawFormatNames()
{
    std::string names;
    for (const std::string_view extension : core::photoExtensions())
    {
        if (extension == ".dng")
            continue;
        names += names.empty() ? "" : ", ";
        for (const char c : extension.substr(1))
            names += c >= 'a' && c <= 'z' ? char(c - 'a' + 'A') : c;
    }
    return names;
}

std::string openedExtensions()
{
    std::string extensions;
    for (const std::string_view extension : core::photoExtensions())
        extensions.append(extension.substr(1)).append(";");
    return extensions + "jpg;jpeg";
}
}
