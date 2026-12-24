#include "app/look_list.h"

#include <algorithm>
#include <memory>
#include <utility>
#include <core/file_system.h>
#include <core/looks.h>
#include "app/dialogs.h"
#include "logic/look_messages.h"
#include "logic/messages.h"

namespace fs = std::filesystem;

namespace desktop
{
LookList::LookList(const Shared & shared, std::function<void()> learn) : m_shared(shared), m_learn(std::move(learn))
{
}

void LookList::open(Message news, Message problem)
{
    m_shared.dialogs.close();
    core::listLooks(m_shared.workspace, m_alive.guard([this, news = std::move(news), problem = std::move(problem),
        number = m_shared.dialogs.number()](const model::Result<model::SavedLooks> & looks) {
        if (!looks)
            m_shared.tell(whyNotChanged(looks.error()));
        else if (m_shared.dialogs.number() == number && !m_shared.dialogs.isOpen())
            show(*looks, news, problem);
        else if (news || problem)
            m_shared.tell(news ? news : problem);
        m_shared.redraw();
    }));
}

void LookList::show(const model::SavedLooks & looks, Message news, Message problem)
{
    std::vector<model::SavedLook> own = looks.looks;
    std::erase_if(own, [](const model::SavedLook & look) { return !look.is_own; });
    m_shared.dialogs.show([this, own = std::move(own), unreadable = looks.problems.size(), news = std::move(news),
        problem = std::move(problem)](const Texts & texts) {
        const auto close = [this] { m_shared.dialogs.close(); };
        DialogContent content{.title = texts("look.own"), .problem = problem ? problem(texts) : std::string(),
            .buttons = {{.label = texts("look.settings_learn"), .action = m_learn},
                {.label = texts("look.add_file"), .action = [this] { add(); }},
                {.label = texts("button.close"), .action = close, .is_default = true}},
            .cancel = close};
        if (news)
            content.lines.push_back(news(texts));
        content.lines.push_back(texts(own.empty() ? "look.none" : "look.own_note"));
        if (unreadable > 0)
            content.lines.push_back(lookFilesLeftOut(unreadable)(texts));
        for (const model::SavedLook & look : own)
            content.fields.push_back({.label = look.label, .note = describeSaved(texts, look),
                .choice = texts(look.is_in_use ? "look.in_use" : "look.not_in_use"), .list = [this, look] { return itemsOf(look); }});
        return content;
    });
}

std::vector<MenuItem> LookList::itemsOf(const model::SavedLook & look)
{
    const Texts & texts = m_shared.texts;
    std::vector<MenuItem> items;
    if (look.is_in_use)
        items.push_back({.label = texts("look.stop_using"), .action = [this, look] { use(look, false); }});
    else
        items.push_back({.label = texts("look.use"), .action = [this, look] { use(look, true); },
            .is_enabled = look.picture_style.has_value()});
    items.push_back({.label = texts("menu.rename"), .action = [this, look] { askName(look); }, .starts_group = true});
    items.push_back({.label = texts("look.save_copy"), .action = [this, look] { saveCopy(look); }});
    items.push_back({.label = texts("preset.delete"), .action = [this, look] { askToDelete(look); }});
    return items;
}

std::function<void(const model::Result<void> &)> LookList::thenOpen(Message success)
{
    m_shared.dialogs.close();
    return m_alive.guard([this, success = std::move(success)](const model::Result<void> & done) {
        open(done ? success : Message(), done ? Message() : whyNotChanged(done.error()));
    });
}

void LookList::use(const model::SavedLook & look, bool is_used)
{
    core::useLook(m_shared.workspace, look.id, is_used, thenOpen(is_used ? lookInUse(look) : aboutLook("look.stopped", look)));
}

void LookList::askName(const model::SavedLook & look)
{
    struct Question
    {
        Message problem;
        bool is_answered = false;
    };
    const auto question = std::make_shared<Question>();
    const auto rename = [this, question, look] {
        if (std::exchange(question->is_answered, true))
            return;
        question->problem = nullptr;
        core::renameLook(m_shared.workspace, look.id, m_shared.dialogs.input(), m_alive.guard(
            [this, question, number = m_shared.dialogs.number()](const model::Result<void> & renamed) {
                question->is_answered = false;
                const bool is_open = m_shared.dialogs.number() == number;
                if (!renamed)
                    question->problem = whyNotChanged(renamed.error());
                else if (is_open)
                    open();
                m_shared.redraw();
            }));
    };
    const auto cancel = [this] { open(); };
    m_shared.dialogs.show([question, rename, cancel](const Texts & texts) {
        return DialogContent{.title = texts("look.rename_title"),
            .problem = question->problem ? question->problem(texts) : std::string(),
            .buttons = {{.label = texts("button.rename"), .action = rename, .is_default = true, .is_enabled = !question->is_answered},
                {.label = texts("button.cancel"), .action = cancel}},
            .cancel = cancel};
    }, look.label);
    m_shared.redraw();
}

void LookList::saveCopy(const model::SavedLook & look)
{
    m_shared.choose_folder({}, m_alive.guard([this, look](const fs::path & folder) {
        core::exportLook(m_shared.workspace, look.id, folder, m_alive.guard([this](const model::Result<fs::path> & file) {
            if (file)
                open([name = core::toUtf8(*file)](const Texts & texts) { return texts("look.copied", {{"name", name}}); });
            else
                open({}, whyNotChanged(file.error()));
        }));
    }));
}

void LookList::add()
{
    m_shared.choose_file(m_shared.texts("look.file_type"), "json", m_alive.guard([this](const fs::path & file) {
        core::importLook(m_shared.workspace, file, m_alive.guard([this](const model::Result<model::SavedLook> & look) {
            open(look ? aboutLook("look.added", *look) : Message(), look ? Message() : whyNotAdded(look.error()));
        }), m_shared.texts("look.from_file"));
    }));
}

void LookList::askToDelete(const model::SavedLook & look)
{
    const auto cancel = [this] { open(); };
    const auto remove = [this, look] {
        core::deleteLook(m_shared.workspace, look.id, thenOpen(aboutLook("look.deleted", look)));
    };
    m_shared.dialogs.show([look, remove, cancel](const Texts & texts) {
        return DialogContent{.title = texts("look.delete_title", {{"name", look.label}}),
            .lines = {texts("look.delete_note")},
            .buttons = {{.label = texts("button.delete"), .action = remove},
                {.label = texts("button.cancel"), .action = cancel, .is_default = true}},
            .cancel = cancel};
    });
    m_shared.redraw();
}
}
