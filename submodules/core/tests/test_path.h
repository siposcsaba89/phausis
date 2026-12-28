#pragma once

#include <filesystem>
#include <iterator>
#include <string>
#include <string_view>

/// Outside Windows a drive is a folder of the root: D:/photos is /D:/photos there.
inline std::string testPath(std::string_view path)
{
#ifdef _WIN32
    return std::string(path);
#else
    return "/" + std::string(path.ends_with(":/") ? path.substr(0, path.size() - 1) : path);
#endif
}

inline std::filesystem::path testDrive(const std::filesystem::path & path)
{
#ifdef _WIN32
    return path.root_name();
#else
    return path.has_relative_path() ? *std::next(path.begin()) : std::filesystem::path();
#endif
}
