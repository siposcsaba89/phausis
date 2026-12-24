#pragma once

#include <string>
#include "app/part.h"

namespace desktop
{
/// Of the choice of the user, or of the system when it is empty.
std::string bestLanguage(const Texts & texts, const std::string & choice);

/// The list of languages, and the change to another one.
class LanguageTasks final : public Part
{
public:
    /// The choice of this run, empty for the one of the system.
    LanguageTasks(const Shared & shared, Texts & texts, std::string choice);

    bool openList(std::string_view name, Rml::Element & button) override;
    std::vector<DialogField> settings(const Texts & texts) override;
    void handle(const SDL_Event & event) override;
private:
    std::vector<MenuItem> choices();
    void choose(const std::string & code);
    void apply();

    const Shared & m_shared;
    Texts & m_texts;
    std::string m_choice;
};
}
