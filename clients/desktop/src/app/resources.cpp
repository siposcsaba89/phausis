#include "app/resources.h"

#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <SDL3/SDL_filesystem.h>

namespace desktop
{
std::filesystem::path fromUtf8(std::string_view text)
{
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

std::string fileUrl(const std::filesystem::path & file)
{
    const std::u8string name = file.generic_u8string();
    const std::string path(name.begin(), name.end());
    std::string url = path.starts_with("//") ? "file:" : path.starts_with('/') ? "file://" : "file:///";
    for (const char c : path)
        if (c == ' ' || c == '%' || c == '#' || c == '?')
            url += std::format("%{:02X}", int(c));
        else
            url += c;
    return url;
}

std::filesystem::path programFolder()
{
    const char * folder = SDL_GetBasePath();
    return folder ? fromUtf8(folder) : std::filesystem::path();
}

std::optional<std::string> readFile(const std::filesystem::path & file)
{
    std::ifstream stream(file, std::ios::binary);
    if (!stream)
        return std::nullopt;
    return std::string(std::istreambuf_iterator<char>(stream), {});
}

Rml::FileHandle ProgramFiles::Open(const Rml::String & path)
{
    auto file = std::make_unique<std::ifstream>(programFolder() / fromUtf8(path), std::ios::binary);
    return *file ? Rml::FileHandle(file.release()) : Rml::FileHandle();
}

void ProgramFiles::Close(Rml::FileHandle file)
{
    delete reinterpret_cast<std::ifstream *>(file);
}

size_t ProgramFiles::Read(void * buffer, size_t size, Rml::FileHandle file)
{
    auto & stream = *reinterpret_cast<std::ifstream *>(file);
    stream.read(static_cast<char *>(buffer), std::streamsize(size));
    return size_t(stream.gcount());
}

bool ProgramFiles::Seek(Rml::FileHandle file, long offset, int origin)
{
    auto & stream = *reinterpret_cast<std::ifstream *>(file);
    stream.clear();
    stream.seekg(offset, origin == SEEK_SET ? std::ios::beg : origin == SEEK_CUR ? std::ios::cur : std::ios::end);
    return bool(stream);
}

size_t ProgramFiles::Tell(Rml::FileHandle file)
{
    return size_t(reinterpret_cast<std::ifstream *>(file)->tellg());
}
}
