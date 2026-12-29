#include <system/other_programs.h>

#include <string_view>
#include <system/android_calls.h>

namespace desktop::system
{
namespace
{
std::vector<std::string> toTexts(const std::vector<std::filesystem::path> & files)
{
    std::vector<std::string> texts;
    for (const std::filesystem::path & file : files)
        texts.push_back(core::toUtf8(file));
    return texts;
}
}

std::optional<std::filesystem::path> exportFolder()
{
    return "/storage/emulated/0/Pictures/PixelLight";
}

std::string shownPath(const std::filesystem::path & path)
{
    const std::string text = core::toUtf8(path);
    for (const std::string_view start : {"/storage/emulated/0/", "/picked/primary/"})
        if (text.starts_with(start) && text.size() > start.size())
            return text.substr(start.size());
    return text;
}

void announcePictures(const std::vector<std::filesystem::path> & files)
{
    android::askAbout("announcePictures", toTexts(files));
}

bool share(const std::vector<std::filesystem::path> & files)
{
    return android::askAbout("share", toTexts(files));
}

bool showManual(const std::string & language)
{
    return android::askAbout("showManual", {language});
}
}
