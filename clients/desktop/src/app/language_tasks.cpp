#include "app/language_tasks.h"

#include <format>
#include <utility>
#include <SDL3/SDL_locale.h>
#include "app/dialogs.h"

namespace desktop
{
std::string bestLanguage(const Texts & texts, const std::string & choice)
{
    std::vector<std::string> codes{choice};
    int count = 0;
    SDL_Locale ** locales = SDL_GetPreferredLocales(&count);
    for (int i = 0; i < count; ++i)
        codes.push_back(locales[i]->country ? std::format("{}-{}", locales[i]->language, locales[i]->country) :
            locales[i]->language);
    SDL_free(locales);
    return texts.bestOf(codes);
}

LanguageTasks::LanguageTasks(const Shared & shared, Texts & texts, std::string choice) :
    m_shared(shared), m_texts(texts), m_choice(std::move(choice))
{
}

bool LanguageTasks::openList(std::string_view name, Rml::Element & button)
{
    if (name != "language")
        return false;
    std::vector<MenuItem> items;
    const auto add = [&](const std::string & code, const std::string & label) {
        items.push_back({.label = label, .action = [this, code] { choose(code); }, .is_chosen = code == m_choice});
    };
    add("", m_texts("language.system"));
    for (const Language & language : m_texts.languages())
        add(language.code, language.name);
    m_shared.dialogs.showList(button, std::move(items));
    return true;
}

void LanguageTasks::handle(const SDL_Event & event)
{
    if (event.type == SDL_EVENT_LOCALE_CHANGED)
        apply();
}

void LanguageTasks::choose(const std::string & code)
{
    if (code == m_choice)
        return;
    m_choice = code;
    m_shared.settings.change([&](common::Settings & settings) { settings.language = code; });
    apply();
}

void LanguageTasks::apply()
{
    const std::string wanted = bestLanguage(m_texts, m_choice);
    if (wanted == m_texts.language())
        return;
    m_texts.choose(wanted);
    m_shared.reload_window();
}
}
