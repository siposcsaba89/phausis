#include "common/private_names.h"

#include <algorithm>
#include <cwctype>
#include <format>
#include <utility>
#include <core/file_system.h>
#include "common/program.h"
#include "wide_text.h"
#ifdef _WIN32
#include <Windows.h>
#include <lmcons.h>
#else
#include <array>
#include <cstdlib>
#include <pwd.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace common
{
namespace
{
constexpr size_t SHORTEST_WORD = 3;
#ifdef _WIN32
constexpr bool HAS_ROOT = false; /// one slash is the start of a full path
#else
constexpr bool HAS_ROOT = true;
#endif
constexpr std::wstring_view BEHIND_PATH = L" (system error"; /// as the core writes it

bool isSeparator(wchar_t c)
{
    return c == L'\\' || c == L'/';
}

size_t afterSeparators(const std::wstring & text, size_t at)
{
    while (at < text.size() && isSeparator(text[at]))
        ++at;
    return at;
}

bool canBeInName(wchar_t c)
{
    return c >= L' ' && !std::wstring_view(L"\"<>|*?:").contains(c);
}

/// In lower case, with one backslash for each group of separators and none at the end.
std::wstring normalised(std::wstring_view folder)
{
    std::wstring result;
    for (const wchar_t c : lowerCase(std::wstring(folder)))
        if (!isSeparator(c))
            result += c;
        else if (!result.ends_with(L'\\'))
            result += L'\\';
    if (result.ends_with(L'\\'))
        result.pop_back();
    return result;
}

/// The place behind the folder, or npos.
size_t endOfFolder(const std::wstring & lower, size_t at, const std::wstring & folder)
{
    for (const wchar_t c : folder)
    {
        if (at >= lower.size())
            return lower.npos;
        if (c == L'\\' ? !isSeparator(lower[at]) : lower[at] != c)
            return lower.npos;
        at = c == L'\\' ? afterSeparators(lower, at) : at + 1;
    }
    return at;
}

bool hasExtension(std::wstring_view name)
{
    for (size_t dot = name.find(L'.'); dot != name.npos; dot = name.find(L'.', dot + 1))
    {
        size_t end = dot + 1;
        bool has_letter = false;
        for (; end < name.size() && isLetterOrDigit(name[end]); ++end)
            has_letter |= std::iswalpha(name[end]) != 0;
        if (has_letter && end - dot >= 3 && end - dot <= 5)
            return true;
    }
    return false;
}
}

struct PrivateNames::Path
{
    std::wstring folder; /// normalised. Empty: there is no path
    size_t end = 0; /// behind the folder and its separators, where the name of the file starts
};

void PrivateNames::addKnown(const fs::path & folder, const std::string & label)
{
    if (!folder.empty())
        m_known[normalised(folder.wstring())] = toWide(label);
#ifdef _WIN32
    std::wstring name(32768, L'\0');
    name.resize(GetShortPathNameW(folder.c_str(), name.data(), DWORD(name.size())));
    if (!name.empty())
        m_known[normalised(name)] = toWide(label);
#endif
}

void PrivateNames::addFolder(const fs::path & folder)
{
    if (!folder.empty())
        m_folders.push_back(normalised(folder.wstring()));
    std::ranges::sort(m_folders, std::greater(), &std::wstring::size);
}

void PrivateNames::addWord(std::wstring word, const std::string & label)
{
    if (word.size() >= SHORTEST_WORD)
        m_words[lowerCase(std::move(word))] = toWide(label);
}

PrivateNames::Path PrivateNames::findPath(const std::wstring & text, const std::wstring & lower, size_t at) const
{
    const auto isAt = [&](size_t place, wchar_t c) { return place < lower.size() && lower[place] == c; };
    const bool starts_word = at == 0 || !isLetterOrDigit(text[at - 1]);
    size_t start = at; /// of the folder without the prefix for long names
    size_t inside = 0;
    size_t quote = text.npos; /// that ends the path
    if (starts_word && std::iswalpha(text[at]) && isAt(at + 1, L':') && at + 2 < text.size() && isSeparator(text[at + 2]))
        inside = afterSeparators(text, at + 2);
    else if (starts_word && isSeparator(text[at]) && (at == 0 || (text[at - 1] != L':' && !isSeparator(text[at - 1]))))
    {
        size_t name = afterSeparators(text, at);
        if (isAt(name, L'?'))
        {
            const size_t unc = afterSeparators(text, name + 1);
            if (unc == name + 1 || lower.compare(unc, 3, L"unc") != 0 || unc + 3 >= text.size() || !isSeparator(text[unc + 3]))
                return {};
            start = unc + 3;
            name = afterSeparators(text, start);
        }
        else if (name - at < 2)
        {
            if (!HAS_ROOT || text[at] != L'/' || (at > 0 && std::wstring_view(L"+)>").contains(text[at - 1])))
                return {};
            if (at > 0 && text[at - 1] == L'"')
                quote = text.find_first_of(L"\"\n", at);
        }
        inside = name;
    }
    if (inside == 0 || inside >= text.size() || !canBeInName(text[inside]) || text[inside] == L' ' || text[inside] == L'.')
        return {};

    size_t end = inside;
    const auto isBehindPath = [&](size_t place) {
        return text[place] == L' ' && (lower.compare(place, BEHIND_PATH.size(), BEHIND_PATH) == 0 ||
            (place + 2 < text.size() && isSeparator(text[place + 1]) && isSeparator(text[place + 2])));
    };
    if (quote != text.npos && text[quote] == L'"')
        end = quote;
    while (end < text.size() && canBeInName(text[end]) && !isBehindPath(end))
        ++end;
    size_t last = end; /// the last group of separators
    while (last > inside && !isSeparator(text[last - 1]))
        --last;
    if (last < end)
    {
        const auto isWhole = [&](const std::wstring & folder) {
            const size_t behind = endOfFolder(lower, start, folder);
            return behind != lower.npos && behind > last && (behind == end || !isLetterOrDigit(text[behind]));
        };
        if (const auto known = std::ranges::find_if(m_folders, isWhole); known != m_folders.end())
            return {*known, endOfFolder(lower, start, *known)};
        if (!hasExtension(std::wstring_view(text).substr(last, end - last)))
            last = end;
    }
    return {normalised(std::wstring_view(text).substr(start, last - start)), last};
}

std::wstring PrivateNames::labelOf(const std::wstring & folder)
{
    const auto number = m_numbers.try_emplace(folder, m_numbers.size() + 1).first->second;
    return std::format(L"<photos{}>", number);
}

std::wstring PrivateNames::replaceWords(const std::wstring & text) const
{
    const std::wstring lower = lowerCase(text);
    std::wstring result;
    for (size_t i = 0; i < text.size();)
    {
        const auto word = i > 0 && isLetterOrDigit(text[i - 1]) ? m_words.end() : std::ranges::find_if(m_words, [&](const auto & entry) {
            const size_t end = i + entry.first.size();
            return lower.compare(i, entry.first.size(), entry.first) == 0 && (end >= text.size() || !isLetterOrDigit(text[end]));
        });
        if (word == m_words.end())
            result += text[i++];
        else
        {
            result += word->second;
            i += word->first.size();
        }
    }
    return result;
}

std::string PrivateNames::replaceIn(std::string_view utf8)
{
    const std::wstring text = toWide(utf8);
    const std::wstring lower = lowerCase(text);
    std::wstring result;
    for (size_t i = 0; i < text.size();)
    {
        const Path path = std::iswalpha(text[i]) || isSeparator(text[i]) ? findPath(text, lower, i) : Path();
        if (path.folder.empty())
        {
            result += text[i++];
            continue;
        }
        size_t known_end = 0;
        std::wstring label;
        for (const auto & [folder, name] : m_known)
            if (const size_t end = endOfFolder(lower, i, folder); end != lower.npos && end > known_end &&
                (end == lower.size() || !isLetterOrDigit(lower[end])))
            {
                known_end = end;
                label = name;
            }
        if (known_end > 0)
        {
            result += label;
            i = known_end;
            while (i < path.end)
                result += text[i++];
        }
        else
        {
            size_t folder_end = path.end;
            while (isSeparator(text[folder_end - 1]))
                --folder_end;
            result += labelOf(path.folder) + text.substr(folder_end, path.end - folder_end);
            i = path.end;
        }
    }
    return toUtf8(replaceWords(result));
}

PrivateNames privateNamesOfThisComputer()
{
    PrivateNames names;
    names.addKnown(core::applicationDataFolder(), "<data>");
    names.addKnown(programFolder(), "<program>");
#ifdef _WIN32
    if (const wchar_t * windows = _wgetenv(L"SystemRoot"))
        names.addKnown(windows, "<windows>");
    if (const wchar_t * home = _wgetenv(L"USERPROFILE"))
        names.addWord(fs::path(home).filename().wstring(), "<user>");
    wchar_t user[UNLEN + 1];
    if (DWORD size = UNLEN + 1; GetUserNameW(user, &size))
        names.addWord(user, "<user>");
    wchar_t computer[MAX_COMPUTERNAME_LENGTH + 1];
    if (DWORD size = MAX_COMPUTERNAME_LENGTH + 1; GetComputerNameW(computer, &size))
        names.addWord(computer, "<computer>");
#else
    if (const char * home = std::getenv("HOME"))
        names.addWord(toWide(fs::path(home).filename().string()), "<user>");
    if (const passwd * user = ::getpwuid(::geteuid()))
        names.addWord(toWide(user->pw_name), "<user>");
    std::array<char, 256> computer{};
    if (::gethostname(computer.data(), computer.size() - 1) == 0)
        names.addWord(toWide(computer.data()), "<computer>");
#endif
    return names;
}
}
