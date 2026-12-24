#include "app/key_page.h"

#include <algorithm>
#include <array>
#include <memory>
#include <utility>
#include "logic/key_texts.h"

namespace desktop
{
namespace
{
constexpr std::pair<Area, const char *> AREAS[] = {{Area::Program, "keys.program"}, {Area::Photos, "keys.photos"},
    {Area::Gallery, "keys.gallery"}, {Area::Editor, "keys.editor"}};

const char * nameOf(Area area)
{
    return std::ranges::find(AREAS, area, &std::pair<Area, const char *>::first)->second;
}

std::string allKeys(const KeyTable::Keys & keys)
{
    std::string text;
    for (const Key & key : keys)
        text += (text.empty() ? "" : " / ") + textOf(key);
    return text;
}

/// Lower case, also of the Hungarian letters.
std::string folded(std::string_view text)
{
    std::string result(text);
    for (size_t i = 0; i < result.size(); ++i)
    {
        uint8_t letter = uint8_t(result[i]);
        const uint8_t before = i > 0 ? uint8_t(result[i - 1]) : 0;
        if ((letter >= 'A' && letter <= 'Z') || (before == 0xC3 && letter >= 0x80 && letter <= 0x9E && letter != 0x97))
            letter += 0x20;
        else if (before == 0xC5 && (letter == 0x90 || letter == 0xB0))
            ++letter;
        result[i] = char(letter);
    }
    return result;
}
}

KeyPage::KeyPage(const Shared & shared) : m_shared(shared)
{
}

void KeyPage::start()
{
    m_step = Step::List;
    m_search.clear();
    m_current.reset();
}

bool KeyPage::leaveQuestion()
{
    return std::exchange(m_step, Step::List) != Step::List;
}

void KeyPage::describe(const Texts & texts, DialogContent & content)
{
    const Rows rows = findRows(texts);
    if (std::ranges::find(rows, m_current) == rows.end() || !m_current)
        m_current = rows.size() > 1 ? rows[1] : std::nullopt;
    content.lines = {question(texts)};
    content.fields = {{.label = texts("keys.search"), .text = m_search, .enter = [this](const std::string & text) {
            m_search = text;
            m_shared.redraw();
        }, .is_long = true}};
    content.list = list(texts, rows);
    const auto cancel = [this] { leaveQuestion(); };
    switch (m_step)
    {
    case Step::List:
        content.buttons = {{.label = texts("keys.reset"), .action = [this] { change(KeyTable::standardKeys(*m_current)); },
                .is_enabled = m_current && m_shared.keys.isChanged(*m_current)},
            {.label = texts("keys.reset_all"), .action = [this] { m_step = Step::ResetAll; },
                .is_enabled = m_shared.keys != KeyTable()}};
        break;
    case Step::Catching:
        content.catch_key = [this](const KeyPress & press) { return take(press); };
        content.buttons = {{.label = texts("keys.none"), .action = [this] { change({}); }},
            {.label = texts("button.cancel"), .action = cancel}};
        break;
    case Step::IsUsed:
        content.buttons = {{.label = texts("keys.take"), .action = [this] {
                KeyTable keys = m_shared.keys;
                keys.set(*m_current, m_wanted);
                save(keys);
            }, .is_default = true}, {.label = texts("button.cancel"), .action = cancel}};
        break;
    case Step::ResetAll:
        content.buttons = {{.label = texts("keys.reset_all"), .action = [this] { save(KeyTable()); }, .is_default = true},
            {.label = texts("button.cancel"), .action = cancel}};
        break;
    }
}

KeyPage::Rows KeyPage::findRows(const Texts & texts) const
{
    Rows rows;
    const std::string wanted = folded(m_search);
    for (const auto & [area, name] : AREAS)
    {
        bool has_heading = false;
        for (size_t i = 0; i < Action::COUNT; ++i)
        {
            const Action action = Action::at(i);
            if (action.info().area != area || !folded(desktop::nameOf(action, texts) + "\n" +
                allKeys(m_shared.keys.keysOf(action))).contains(wanted))
                continue;
            if (!std::exchange(has_heading, true))
                rows.push_back(std::nullopt);
            rows.push_back(action);
        }
    }
    return rows;
}

DialogList KeyPage::list(const Texts & texts, Rows found)
{
    const auto rows = std::make_shared<const Rows>(std::move(found));
    DialogList list{.count = std::max<size_t>(rows->size(), 1),
        .row = [this, &texts, rows](size_t row) { return describeRow(texts, *rows, row); },
        .open = [this, rows](size_t row) {
            if (row >= rows->size() || !(*rows)[row])
                return;
            m_current = (*rows)[row];
            m_step = Step::Catching;
            m_refused.reset();
        }};
    if (m_step == Step::List || m_step == Step::Catching)
        list.move = [this, rows](int step) {
            for (auto row = std::ranges::find(*rows, m_current) - rows->begin() + step; row >= 0 && row < std::ssize(*rows); row += step)
                if ((*rows)[size_t(row)])
                {
                    m_current = (*rows)[size_t(row)];
                    return;
                }
        };
    if (m_current)
        list.current = size_t(std::ranges::find(*rows, m_current) - rows->begin());
    return list;
}

DialogRow KeyPage::describeRow(const Texts & texts, const Rows & rows, size_t row) const
{
    if (rows.empty())
        return {.label = texts("keys.nothing_found")};
    if (const std::optional<Action> action = rows[row])
        return {.label = desktop::nameOf(*action, texts), .value = allKeys(m_shared.keys.keysOf(*action)), .can_open = true,
            .is_changed = m_shared.keys.isChanged(*action)};
    return {.label = texts(nameOf(rows[row + 1]->info().area)), .is_heading = true};
}

std::string KeyPage::question(const Texts & texts) const
{
    if (m_step == Step::ResetAll)
        return texts("keys.reset_question");
    if (m_step == Step::List || !m_current)
        return texts("keys.help");
    const std::string action = desktop::nameOf(*m_current, texts);
    if (m_step == Step::Catching && m_refused)
        return m_refused->empty() ? texts("keys.no_such_key", {{"action", action}}) :
            texts("keys.not_possible", {{"key", *m_refused}, {"action", action}});
    if (m_step == Step::Catching)
        return texts("keys.press", {{"action", action}});
    std::string users;
    for (const Action user : m_users)
        users += (users.empty() ? "" : ", ") + desktop::nameOf(user, texts);
    return texts("keys.is_used", {{"key", allKeys(m_wanted)}, {"other", users}, {"action", action}});
}

bool KeyPage::take(const KeyPress & press)
{
    constexpr uint32_t FOR_DIALOG[] = {KeyPress::Escape, KeyPress::Return, '\t', ' '};
    constexpr uint32_t ONLY_HELD = 0x40000000; // Ctrl and other keys without a character
    if (m_step != Step::Catching || (press.key >= ONLY_HELD && !press.alt))
        return false;
    const KeyTable::Keys standard = KeyTable::standardKeys(*m_current);
    if (std::ranges::any_of(standard, [&](const Key & key) { return fits(key, press); }))
        change(standard);
    else if (std::ranges::contains(FOR_DIALOG, press.key))
        return false;
    else if (const std::optional<Key> key = KeyTable::keyFor(press))
        change({*key});
    else
        m_refused.emplace();
    return true;
}

void KeyPage::change(KeyTable::Keys keys)
{
    const auto users = m_shared.keys.usersOf(keys, *m_current);
    if (!users)
    {
        m_refused = allKeys(keys);
        return;
    }
    if (!users->empty())
    {
        m_users = *users;
        m_wanted = std::move(keys);
        m_step = Step::IsUsed;
        return;
    }
    KeyTable changed = m_shared.keys;
    changed.set(*m_current, keys);
    save(changed);
}

void KeyPage::save(const KeyTable & keys)
{
    m_step = Step::List;
    m_shared.settings.change([before = m_shared.keys.entries(), after = keys.entries()](common::Settings & settings) {
        applyChanges(before, after, settings.keys);
    });
}
}
