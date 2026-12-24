#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <RmlUi/Core/FileInterface.h>

namespace desktop
{
/// The folder with ui, fonts and profiles, next to the program.
std::filesystem::path programFolder();
std::optional<std::string> readFile(const std::filesystem::path & file);
std::filesystem::path fromUtf8(std::string_view text);
/// For the browser.
std::string fileUrl(const std::filesystem::path & file);

/// RmlUi's own version cannot open every Windows path.
class ProgramFiles : public Rml::FileInterface
{
public:
    Rml::FileHandle Open(const Rml::String & path) override;
    void Close(Rml::FileHandle file) override;
    size_t Read(void * buffer, size_t size, Rml::FileHandle file) override;
    bool Seek(Rml::FileHandle file, long offset, int origin) override;
    size_t Tell(Rml::FileHandle file) override;
};
}
