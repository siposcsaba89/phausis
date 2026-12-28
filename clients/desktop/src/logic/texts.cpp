#include "logic/texts.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <fstream>
#include <span>
#include <system_error>
#include <nlohmann/json.hpp>
#include <core/file_system.h>
#include <log/log.h>

namespace fs = std::filesystem;

namespace desktop
{
namespace
{
void replaceAll(std::string & text, std::string_view what, std::string_view with)
{
    for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + with.size()))
        text.replace(at, what.size(), with);
}

std::string escaped(std::string text)
{
    replaceAll(text, "&", "&amp;");
    replaceAll(text, "<", "&lt;");
    replaceAll(text, ">", "&gt;");
    replaceAll(text, "\"", "&quot;");
    return text;
}
}

model::Result<Texts> Texts::load(const fs::path & folder)
{
    Texts texts;
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
    {
        if (it->path().extension() != ".json")
            continue;
        std::ifstream stream(it->path(), std::ios::binary);
        const nlohmann::json json = nlohmann::json::parse(stream, nullptr, false);
        if (!json.is_object() || !std::ranges::all_of(json, [](const auto & text) { return text.is_string(); }))
        {
            logging::warning("The language file {} is damaged", logging::quoted(it->path()));
            continue;
        }
        texts.m_languages[core::toUtf8(it->path().stem())] = json.get<Table>();
    }
    if (!texts.m_languages.contains(ENGLISH))
        return std::unexpected(model::Error{model::ErrorCode::NotFound, "the English texts are missing or damaged"});
    return texts;
}

std::vector<Language> Texts::languages() const
{
    std::vector<Language> languages;
    for (const auto & [code, table] : m_languages)
    {
        const auto name = table.find("language.name");
        languages.push_back({code, name == table.end() ? code : name->second});
    }
    return languages;
}

const std::string & Texts::language() const
{
    return m_language;
}

bool Texts::choose(std::string_view code)
{
    if (!m_languages.contains(code))
        return false;
    m_language = code;
    return true;
}

std::string Texts::bestOf(const std::vector<std::string> & codes) const
{
    for (const std::string & code : codes)
        for (const std::string & known : {code, code.substr(0, code.find_first_of("-_"))})
            if (m_languages.contains(known))
                return known;
    return std::string(ENGLISH);
}

const std::string * Texts::lookUp(std::string_view key) const
{
    for (const std::string_view code : {std::string_view(m_language), ENGLISH})
    {
        const Table & table = m_languages.find(code)->second;
        if (const auto text = table.find(key); text != table.end())
            return &text->second;
    }
    return nullptr;
}

std::optional<std::string> Texts::find(std::string_view key) const
{
    const std::string * text = lookUp(key);
    return text ? std::optional(*text) : std::nullopt;
}

std::string Texts::fill(std::string_view text, std::span<const std::pair<std::string_view, std::string>> values) const
{
    std::string result; // a value that was filled in is not looked at again
    while (!text.empty())
    {
        const size_t start = text.find('{');
        const size_t end = text.find('}', start);
        result += text.substr(0, start);
        if (end == std::string_view::npos)
            return start == std::string_view::npos ? result : result.append(text.substr(start));
        const std::string_view name = text.substr(start + 1, end - start - 1);
        const auto value = std::ranges::find(values, name, &std::pair<std::string_view, std::string>::first);
        if (value != values.end())
            result += value->second;
        else if (const auto common = m_common.find(name); common != m_common.end())
            result += common->second;
        else
            result += text.substr(start, end + 1 - start);
        text.remove_prefix(end + 1);
    }
    return result;
}

void Texts::setCommonValues(Table values)
{
    m_common = std::move(values);
}

std::string Texts::operator()(std::string_view key, Values values) const
{
    const std::string * text = lookUp(key);
    return text ? fill(*text, values) : std::string(key);
}

std::string Texts::counted(std::string_view key, uint64_t count, Values values) const
{
    const std::string one = std::string(key) + ".one";
    const std::string other = std::string(key) + ".other";
    const Table & table = m_languages.find(m_language)->second;
    const bool has_one = table.contains(one) || (!table.contains(other) && lookUp(one));
    const std::string * text = lookUp(count == 1 && has_one ? one : other);
    std::vector<std::pair<std::string_view, std::string>> all(values);
    all.push_back({"count", this->count(count)});
    return text ? fill(*text, all) : std::string(key);
}

std::string Texts::translateRml(std::string_view rml, Values values) const
{
    std::string result;
    for (size_t start = rml.find("[["); start != std::string_view::npos; start = rml.find("[["))
    {
        const size_t end = rml.find("]]", start);
        if (end == std::string_view::npos)
            break;
        result += rml.substr(0, start);
        result += escaped((*this)(rml.substr(start + 2, end - start - 2), values));
        rml.remove_prefix(end + 2);
    }
    return result.append(rml);
}

std::string Texts::number(double value, int decimals, bool with_plus) const
{
    std::string text = with_plus ? std::format("{:+.{}f}", value, decimals) : std::format("{:.{}f}", value, decimals);
    replaceAll(text, ".", (*this)("format.decimal"));
    return text;
}

std::string Texts::count(uint64_t value) const
{
    std::string text = std::to_string(value);
    const std::string from = (*this)("format.group_from");
    uint64_t smallest = 0;
    std::from_chars(from.data(), from.data() + from.size(), smallest);
    if (value >= smallest)
        for (size_t at = text.size(); at > 3;)
            text.insert(at -= 3, (*this)("format.group"));
    return text;
}

std::string Texts::percent(double value, int decimals) const
{
    return (*this)("format.percent", {{"number", number(value, decimals)}});
}

std::string Texts::date(std::chrono::local_seconds time) const
{
    const auto day = std::chrono::floor<std::chrono::days>(time);
    const std::chrono::year_month_day date(day);
    const std::chrono::hh_mm_ss clock(time - day);
    return (*this)("format.date", {{"year", std::to_string(int(date.year()))},
        {"month", (*this)("month." + std::to_string(unsigned(date.month())))},
        {"day", std::to_string(unsigned(date.day()))},
        {"time", std::format("{:02}:{:02}", clock.hours().count(), clock.minutes().count())}});
}

std::string Texts::day(std::chrono::year_month_day day) const
{
    return (*this)("format.day", {{"year", std::to_string(int(day.year()))},
        {"month", (*this)("month." + std::to_string(unsigned(day.month())))},
        {"day", std::to_string(unsigned(day.day()))}});
}
}
