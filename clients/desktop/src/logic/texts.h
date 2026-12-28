#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <model/error.h>

namespace desktop
{
struct Language
{
    std::string code; /// the name of its file, such as hu
    std::string name; /// in the language itself
};

/// All texts of the window, in the chosen language. A text that is missing there is in English.
class Texts
{
public:
    /// The values for the places in a text, such as {name}.
    using Values = std::initializer_list<std::pair<std::string_view, std::string>>;

    static constexpr std::string_view ENGLISH = "en";

    /// Reads a folder with one JSON file for each language, and chooses English.
    static model::Result<Texts> load(const std::filesystem::path & folder);

    std::vector<Language> languages() const;
    const std::string & language() const;
    /// False when there is no such language.
    bool choose(std::string_view code);
    /// The first one that exists, otherwise English. Knows also longer codes such as en-GB.
    std::string bestOf(const std::vector<std::string> & codes) const;

    /// For places in any text, such as {key.undo}. Of the last call.
    void setCommonValues(std::map<std::string, std::string, std::less<>> values);

    /// A missing text is its key.
    std::string operator()(std::string_view key, Values values = {}) const;
    std::optional<std::string> find(std::string_view key) const;
    /// Chooses between key.one and key.other, and fills in {count}.
    std::string counted(std::string_view key, uint64_t count, Values values = {}) const;
    /// Replaces each [[key]] by its text with the values.
    std::string translateRml(std::string_view rml, Values values = {}) const;

    std::string number(double value, int decimals, bool with_plus = false) const;
    /// Large numbers are grouped.
    std::string count(uint64_t value) const;
    std::string percent(double value, int decimals = 0) const;
    std::string date(std::chrono::local_seconds time) const;
    std::string day(std::chrono::year_month_day day) const;
private:
    using Table = std::map<std::string, std::string, std::less<>>;

    const std::string * lookUp(std::string_view key) const;
    std::string fill(std::string_view text, std::span<const std::pair<std::string_view, std::string>> values) const;

    std::map<std::string, Table, std::less<>> m_languages;
    std::string m_language{ENGLISH};
    Table m_common;
};

/// A sentence that is made when it is shown, so it follows the language. Empty: no sentence.
using Message = std::function<std::string(const Texts &)>;
}
