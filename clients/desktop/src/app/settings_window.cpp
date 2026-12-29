#include "app/settings_window.h"

#include <algorithm>
#include <format>
#include <set>
#include <SDL3/SDL_misc.h>
#include <common/version.h>
#include <model/append.h>
#include <model/program_name.h>
#include "app/dialogs.h"
#include "app/resources.h"
#include <system/file_browser.h>

namespace desktop
{
namespace
{
constexpr const char * PUBLISHER = "Csaba Sipos";
constexpr std::string_view LIBRAW_PAGE = "https://www.libraw.org";
constexpr std::string_view LIBRAW_SITE = LIBRAW_PAGE.substr(LIBRAW_PAGE.find("www"));
}

SettingsWindow::SettingsWindow(const Shared & shared, const Parts & parts) : m_shared(shared), m_parts(parts), m_keys(shared)
{
}

void SettingsWindow::addActions(Actions & actions)
{
    actions.add("settings", {[this] { open(); }});
}

void SettingsWindow::open()
{
    show(Page::General);
    m_shared.dialogs.show([this](const Texts & texts) { return describe(texts); });
}

void SettingsWindow::show(Page page)
{
    m_page = page;
    m_keys.start();
    m_current_credit = 0;
    if (page == Page::About && m_credits.empty())
        m_credits = readLookCredits(programFolder() / "profiles");
    m_shared.redraw();
}

DialogContent SettingsWindow::describe(const Texts & texts)
{
    DialogContent content{.title = texts("settings_window.title")};
    for (const auto & [page, name] : {std::pair(Page::General, "settings_window.general"), {Page::Keys, "settings_window.keys"},
             {Page::About, "settings_window.about"}})
        content.tabs.push_back({texts(name), [this, page] { show(page); }, m_page == page});
    const auto close = [this] {
        m_shared.dialogs.close();
        m_shared.redraw();
    };
    content.cancel = [this, close] {
        if (!m_keys.leaveQuestion())
            close();
    };
    switch (m_page)
    {
    case Page::General: describeGeneral(texts, content); break;
    case Page::Keys: m_keys.describe(texts, content); break;
    case Page::About: describeAbout(texts, content); break;
    }
    if (!content.catch_key && std::ranges::none_of(content.buttons, &DialogButton::is_default))
        content.buttons.push_back({.label = texts("button.close"), .action = close, .is_default = true});
    return content;
}

void SettingsWindow::describeGeneral(const Texts & texts, DialogContent & content) const
{
    for (const auto & part : m_parts)
        model::append(content.fields, part->settings(texts));
    content.fields.push_back({.label = texts("action_name.full_screen"),
        .is_on = m_shared.actions.state("full_screen").is_on,
        .toggle = [this](bool) { m_shared.actions.run("full_screen"); }});
}

void SettingsWindow::describeAbout(const Texts & texts, DialogContent & content)
{
    content.fields = {{.label = texts("about.version"), .value = std::format("{} {}", model::FULL_PROGRAM_NAME, common::buildVersion())},
        {.label = texts("about.publisher"), .value = PUBLISHER},
        {.label = texts("about.libraw"), .note = texts("about.libraw_note"), .button = std::string(LIBRAW_SITE),
            .press = [] { SDL_OpenURL(LIBRAW_PAGE.data()); }}};
    if (system::hasFileBrowser())
        content.fields.insert(content.fields.begin() + 2,
            DialogField{.label = texts("about.licences"), .note = texts("about.licences_note"), .button = texts("about.open_folder"),
                .press = [this] { m_shared.showInExplorer(programFolder() / "licences", true); }});
    std::vector<DialogRow> rows;
    std::vector<std::string> pages;
    std::set<std::string> licences;
    const auto add = [&](DialogRow row, const std::string & page) {
        row.can_open = !page.empty();
        rows.push_back(std::move(row));
        pages.push_back(page);
    };
    for (const LookCredit & credit : m_credits)
    {
        add({.label = credit.author, .value = credit.look, .note = credit.licence}, credit.page);
        licences.insert(credit.licence);
    }
    add({.label = texts("about.photo_licences"), .is_heading = true}, "");
    for (const std::string & licence : licences)
        if (const std::string page = pageOfLicence(licence); !page.empty())
            add({.label = licence, .value = page}, page);
    content.list = DialogList{.title = texts("about.credits"),
        .count = rows.size(),
        .row = [rows](size_t row) { return rows[row]; },
        .open = [this, pages](size_t row) {
            m_current_credit = row;
            if (!pages[row].empty())
                SDL_OpenURL(pages[row].c_str());
        },
        .current = m_current_credit,
        .move = [this, count = rows.size()](int step) {
            m_current_credit = size_t(std::clamp(int(m_current_credit) + step, 0, int(count) - 1));
        }};
}
}
