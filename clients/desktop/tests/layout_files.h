#pragma once

#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <set>
#include <string>
#include <logic/layout.h>

inline std::string readText(const std::filesystem::path & file)
{
    std::ifstream stream(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), {}};
}

/// The first group of every match.
inline std::set<std::string> findAll(const std::string & text, const std::string & pattern)
{
    const std::regex regex(pattern);
    std::set<std::string> found;
    for (auto it = std::sregex_iterator(text.begin(), text.end(), regex); it != std::sregex_iterator(); ++it)
        found.insert((*it)[1]);
    return found;
}

/// Its main.rml and the templates in it.
inline std::string readLayout(const desktop::Layout & layout)
{
    const std::filesystem::path folder = std::filesystem::path(DESKTOP_FOLDER) / layout.folder;
    const std::string main = readText(folder / "main.rml");
    std::string all = main;
    for (const std::string & file : findAll(main, R"rx(type="text/template" href="([^"]+)")rx"))
        all += readText(folder / file);
    return all;
}
