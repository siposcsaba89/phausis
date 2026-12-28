#pragma once

#include <cstddef>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace common
{
/// Takes private names out of texts: every folder becomes <photos1>, <photos2> and so on, the same folder always the same one.
/// Names of files stay. It knows paths of Windows with slashes both ways, doubled as in JSON, and on other computers. Outside
/// Windows it also knows paths that start with one slash.
class PrivateNames
{
public:
    /// Folders of the program that are not private, with their labels.
    void addKnown(const std::filesystem::path & folder, const std::string & label);
    /// A folder that is mentioned in a sentence can only be told from a file when it is known.
    void addFolder(const std::filesystem::path & folder);
    /// Such as the name of the user. Only whole words are replaced, and none with less than three letters.
    void addWord(std::wstring word, const std::string & label);

    std::string replaceIn(std::string_view text);
private:
    struct Path;

    Path findPath(const std::wstring & text, const std::wstring & lower, size_t at) const;
    std::wstring labelOf(const std::wstring & folder);
    std::wstring replaceWords(const std::wstring & text) const;

    std::map<std::wstring, std::wstring> m_known; /// labels by folder. Folders are in lower case with single separators
    std::vector<std::wstring> m_folders;
    std::map<std::wstring, std::wstring> m_words;
    std::map<std::wstring, size_t> m_numbers;
};

/// With the names of this user and this computer.
PrivateNames privateNamesOfThisComputer();
}
