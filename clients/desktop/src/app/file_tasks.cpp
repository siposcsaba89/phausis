#include "app/file_tasks.h"

#include <algorithm>
#include <utility>
#include <core/file_system.h>
#include <core/jpeg_pairs.h>
#include <core/folder_changes.h>
#include <model/append.h>
#include "logic/file_messages.h"
#include "logic/key_texts.h"
#include "logic/messages.h"
#include <system/file_browser.h>

namespace fs = std::filesystem;

namespace desktop
{
namespace
{
bool isPartOf(const Rml::Element * element, const std::string & id)
{
    while (element && element->GetId() != id)
        element = element->GetParentNode();
    return element != nullptr;
}

model::Point middleOf(Rml::Element & element)
{
    const Rml::Vector2f corner = element.GetAbsoluteOffset(Rml::BoxArea::Border);
    const Rml::Vector2f size = element.GetBox().GetSize(Rml::BoxArea::Border);
    return {corner.x + size.x * 0.5f, corner.y + size.y * 0.5f};
}
}

struct FileTasks::Question
{
    Message problem;
    bool is_answered = false;
};

FileTasks::FileTasks(const Shared & shared, Others others, Callbacks callbacks) :
    m_shared(shared),
    m_others(others),
    m_workspace(shared.workspace),
    m_ui(shared.ui),
    m_dialogs(shared.dialogs),
    m_progress(shared.progress),
    m_steps(shared.steps),
    m_gallery(shared.gallery),
    m_explorer(shared.explorer),
    m_editor(shared.editor),
    m_callbacks(std::move(callbacks)),
    m_subscription(m_workspace.subscribe([this](const core::Event & event) { handle(event); }))
{
}

FileTasks::~FileTasks()
{
    m_workspace.unsubscribe(m_subscription);
}

void FileTasks::tell(Message message)
{
    if (message)
        m_editor.showNotice(std::move(message));
}

bool FileTasks::areNeeded(const Photos & photos)
{
    if (!m_workspace.jobs().isWaiting(core::JobKind::Export, photos))
        return false;
    tell(simple("files.being_exported"));
    return true;
}

std::function<void()> FileTasks::closing()
{
    return [this] { m_dialogs.close(); };
}

std::optional<fs::path> FileTasks::chosenFolder() const
{
    const FolderTree & tree = m_explorer.tree();
    if (tree.cursor() >= 0 && tree.rows()[size_t(tree.cursor())].kind != FolderRow::Kind::Title)
        return tree.rows()[size_t(tree.cursor())].path;
    return m_gallery.folder();
}

bool FileTasks::isInTree() const
{
    return m_shared.is_in_gallery() && m_explorer.isShown() && m_explorer.view().hasFocus();
}

void FileTasks::addActions(Actions & actions)
{
    const auto add = [&](Action action, void (FileTasks::*task)(), std::function<bool()> is_enabled = nullptr) {
        actions.add(action, {.run = [this, task] {
            if (!m_shared.is_in_gallery())
                m_callbacks.leave_crop();
            m_editor.finishKeys();
            (this->*task)();
        }, .is_enabled = std::move(is_enabled)});
    };
    add("rename", &FileTasks::rename);
    add("recycle", &FileTasks::recycle);
    add("new_folder", &FileTasks::makeFolder, [this] { return chosenFolder().has_value(); });
    actions.add("collapse_folders", {[this] { collapseFolders(); }});
    actions.add("tidy_jpegs", {[this] { tidyJpegs(); }});
}

void FileTasks::rename()
{
    const Photos photos = m_editor.isChanging() || isInTree() ? Photos() : m_shared.chosenPhotos();
    if (areNeeded(photos))
        return;
    if (photos.size() == 1)
        askName(photos.front());
    else if (!photos.empty())
        askNames();
}

void FileTasks::recycle()
{
    if (isInTree() && m_explorer.tree().cursor() >= 0)
        return deleteFolder(*chosenFolder());
    if (m_editor.isChanging() || isInTree())
        return;
    if (const Photos photos = m_shared.chosenPhotos(); !photos.empty())
        askToRecycle(photos);
}

void FileTasks::makeFolder()
{
    if (const auto folder = chosenFolder(); folder && m_shared.is_in_gallery())
        askFolderName(*folder);
}

void FileTasks::collapseFolders()
{
    m_explorer.tree().collapse();
    m_shared.redraw();
}

void FileTasks::openMenu(Rml::Element * element, model::Point place)
{
    if (m_editor.isChanging())
        return;
    if (!m_shared.is_in_gallery())
    {
        if (element && element->GetId() == "photo")
            showPhotoMenu(place);
        return;
    }
    if (m_shared.is_large())
    {
        if (isPartOf(element, "large-photo"))
            showPhotoMenu(place);
        return;
    }
    if (const int row = m_explorer.view().rowAt(element); row >= 0)
    {
        const FolderRow folder = m_explorer.tree().rows()[size_t(row)];
        if (folder.kind == FolderRow::Kind::Title)
            return;
        m_explorer.tree().setCursor(row);
        m_explorer.view().focus();
        showFolderMenu(folder, place);
    }
    else if (const int photo = m_ui.gallery().photoAt(element); photo >= 0)
    {
        m_explorer.view().leave();
        m_gallery.visit(photo);
        showPhotoMenu(place);
    }
}

void FileTasks::openMenuByKey()
{
    if (m_ui.isTyping())
        return;
    if (isInTree())
    {
        const int row = m_explorer.tree().cursor();
        if (Rml::Element * element = m_explorer.view().elementOf(row))
            showFolderMenu(m_explorer.tree().rows()[size_t(row)], middleOf(*element));
        return;
    }
    Rml::Element * element = m_shared.is_large() ? m_ui.document().GetElementById("large-photo") :
        m_shared.is_in_gallery() ? m_ui.gallery().elementOf(m_gallery.current()) : m_ui.document().GetElementById("photo");
    if (element)
        showPhotoMenu(middleOf(*element));
}

FileTasks::Chosen FileTasks::chosen() const
{
    Chosen chosen{.photos = m_shared.chosenPhotos(), .with_groups = m_shared.chosenWithGroups()};
    chosen.has_raw = !withoutJpegs(chosen.with_groups).empty();
    chosen.can_copy = !withoutJpegs(m_shared.currentPhoto()).empty();
    chosen.can_paste = chosen.has_raw && m_others.settings.canPaste();
    chosen.can_recycle = !chosen.photos.empty() && core::hasRecycleBin();
    return chosen;
}

void FileTasks::showPhotoMenu(model::Point place)
{
    m_editor.finishKeys();
    const Chosen now = chosen();
    const Photos & photos = now.photos, & with_groups = now.with_groups;
    if (photos.empty() || m_editor.isChanging())
        return;
    const Texts & texts = m_ui.texts();
    std::vector<MenuItem> items;
    if (m_shared.is_in_gallery())
        items.push_back({.label = texts("menu.open"),
            .action = [this, photo = m_gallery.current(), list = m_gallery.listNumber()] {
                if (list == m_gallery.listNumber())
                    m_callbacks.open_photo(photo);
            },
            .keys = "Enter"});
    if (m_shared.is_in_gallery() && !m_shared.is_large())
        items.push_back({.label = texts("menu.large_view"), .action = [this] { m_shared.actions.run("large_view"); },
            .keys = m_shared.keyOf("large_view")});
    if (m_shared.is_in_gallery())
        items.push_back({.label = texts("menu.side_by_side"), .action = [this] { m_shared.actions.run("side_by_side"); },
            .keys = m_shared.keyOf("side_by_side")});
    if (m_shared.is_in_gallery())
        model::append(items, m_others.groups.menuItems());
    const Photos current = m_shared.currentPhoto();
    const auto settings = [&](std::string_view label, SettingsAction action, const Photos & of, std::string keys, bool is_enabled) {
        items.push_back({.label = texts(label),
            .action = [this, action, of] { m_others.settings.run(action, of); },
            .keys = std::move(keys),
            .starts_group = action == SettingsAction::Copy && !items.empty(),
            .is_enabled = is_enabled});
    };
    settings("menu.copy_settings", SettingsAction::Copy, current, m_shared.keyOf("copy_settings"), now.can_copy);
    settings("menu.paste_settings", SettingsAction::Paste, with_groups, m_shared.keyOf("paste_settings"), now.can_paste);
    settings("menu.choose_settings", SettingsAction::Choose, with_groups, m_shared.keyOf("choose_settings"), now.can_paste);
    settings("menu.reset_settings", SettingsAction::Reset, with_groups, "", now.has_raw);
    items.push_back({.label = texts("menu.presets"), .action = [this, place] { m_others.presets.showMenu(place); },
        .is_enabled = now.has_raw});
    items.push_back({.label = texts("menu.stars"), .action = [this, photos, place] { showRatingMenu(photos, place); },
        .keys = textOfStarKeys(m_shared.keys), .starts_group = true});
    const auto flag = [&](std::string_view label, core::Flag value, Action action) {
        items.push_back({.label = texts(label),
            .action = [this, photos, value] { m_others.marks.set(photos, {.flag = value}); },
            .keys = m_shared.keyOf(action)});
    };
    flag("menu.pick", core::Flag::Picked, "pick");
    flag("menu.reject", core::Flag::Rejected, "reject");
    flag("menu.no_flag", core::Flag::None, "unflag");
    items.push_back({.label = texts("menu.export"), .action = [this, with_groups] { m_others.exporting.ask(with_groups); },
        .keys = m_shared.keyOf("export"), .starts_group = true, .is_enabled = now.has_raw});
    if (system::hasFileBrowser())
        items.push_back({.label = texts("menu.show_in_explorer"),
            .action = [this, current] { m_shared.showInExplorer(current.front().path, false); }});
    items.push_back({.label = texts("menu.rename"), 
        .action = [this, current, is_group = photos.size() > 1] { is_group ? askNames() : askName(current.front()); },
        .keys = m_shared.keyOf("rename"),
        .starts_group = true});
    items.push_back({.label = texts("menu.move"), .action = [this, photos] { askTarget(photos); }});
    items.push_back({.label = texts("menu.recycle"),
        .action = [this, photos] { askToRecycle(photos); },
        .keys = m_shared.keyOf("recycle"),
        .starts_group = true,
        .is_enabled = now.can_recycle});
    m_dialogs.showMenu(std::move(items), place);
    m_shared.redraw();
}

void FileTasks::showRatingMenu(const Photos & photos, model::Point place)
{
    std::vector<MenuItem> items;
    for (int rating = core::Mark::MAX_RATING; rating >= 0; --rating)
        items.push_back({.label = rating > 0 ? m_ui.texts().counted("menu.rate", uint64_t(rating)) : m_ui.texts()("menu.no_stars"),
            .action = [this, photos, rating] { m_others.marks.set(photos, {.rating = rating}); },
            .keys = m_shared.keyOf(*Action::find("rate_" + std::to_string(rating)))});
    m_dialogs.showMenu(std::move(items), place);
    m_shared.redraw();
}

void FileTasks::showFolderMenu(const FolderRow & row, model::Point place)
{
    const Texts & texts = m_ui.texts();
    const fs::path folder = row.path;
    const bool is_favourite = std::ranges::any_of(m_explorer.tree().favourites(), [&](const fs::path & other) {
        return isSamePath(other, folder);
    });
    std::vector<MenuItem> items{
        {.label = texts("menu.new_folder"), .action = [this, folder] { askFolderName(folder); }, .keys = m_shared.keyOf("new_folder")},
        {.label = texts(is_favourite ? "menu.remove_favourite" : "menu.add_favourite"),
            .action = [this, folder] {
                m_explorer.tree().toggleFavourite(folder);
                m_shared.redraw();
            }}};
    if (system::hasFileBrowser())
        items.insert(items.begin() + 1,
            MenuItem{.label = texts("menu.show_in_explorer"), .action = [this, folder] { m_shared.showInExplorer(folder, true); }});
    if (row.is_shown)
        items.push_back({.label = texts("menu.tidy"), .action = [this] { tidyJpegs(); }, .is_enabled = canTidy()});
    items.push_back({.label = texts("menu.collapse"), .action = [this] { collapseFolders(); }, .starts_group = true});
    if (folder.has_relative_path())
        items.push_back({.label = texts("menu.delete_folder"),
            .action = [this, folder] { deleteFolder(folder); },
            .keys = m_shared.keyOf("recycle"),
            .starts_group = true});
    m_dialogs.showMenu(std::move(items), place);
    m_shared.redraw();
}

void FileTasks::askName(const model::PhotoId & photo)
{
    const auto question = std::make_shared<Question>();
    const std::string old_name = core::toUtf8(photo.path.stem());
    const auto rename = [this, question, photo, old_name] {
        const std::string name = m_dialogs.input();
        if (question->is_answered)
            return;
        if (name == old_name)
            return m_dialogs.close();
        question->is_answered = true;
        question->problem = nullptr;
        const auto renamed = ifAlive([this, question, photo, number = m_dialogs.number()](
            const model::Result<core::MovedFiles> & moved) {
            question->is_answered = false;
            const bool is_open = m_dialogs.number() == number;
            if (moved)
            {
                if (is_open)
                    m_dialogs.close();
                m_steps.remember(moved->group, [](const core::Job & step, bool back) { return describeRenaming(step, back); });
                tell(leftBehind(moved->left));
            }
            else if (is_open)
                question->problem = whyNotRenamed(photo.path, moved.error());
            else
                tell(whyNotRenamed(photo.path, moved.error()));
            m_steps.end();
        });
        m_steps.add([this, photo, name, renamed] { core::renamePhoto(m_workspace, photo, name, renamed); });
        m_shared.redraw();
    };
    m_dialogs.show([this, question, rename, is_jpeg = core::isJpegName(photo.path),
        extension = core::toUtf8(photo.path.extension())](const Texts & texts) {
        return DialogContent{.title = texts("rename.title"),
            .lines = {texts(is_jpeg ? "rename.jpeg" : "rename.others")},
            .ending = extension,
            .problem = question->problem ? question->problem(texts) : std::string(),
            .buttons = {{.label = texts("button.rename"), .action = rename, .is_default = true,
                            .is_enabled = !question->is_answered},
                {.label = texts("button.cancel"), .action = closing()}},
            .cancel = closing()};
    }, old_name);
    m_shared.redraw();
}

void FileTasks::askNames()
{
    std::vector<core::PhotoToName> photos;
    for (const int index : m_gallery.selection())
    {
        const GalleryPhoto & photo = m_gallery.photos()[size_t(index)];
        photos.push_back({{photo.stamp.path}, photo.capture_time});
    }
    m_others.renaming.ask(std::move(photos));
}

void FileTasks::askTarget(const Photos & photos)
{
    if (areNeeded(photos))
        return;
    m_shared.choose_folder(photos.front().path.parent_path(), ifAlive([this, photos](const fs::path & folder) {
        move(photos, folder);
    }));
}

void FileTasks::move(const Photos & photos, const fs::path & folder)
{
    struct Target
    {
        model::Result<fs::path> folder;
        bool is_other_drive = false;
    };
    const auto answer = m_workspace.onMainThread<Target>(ifAlive([this, photos](const Target & target) {
        if (!target.folder)
            tell(couldNotMove(target.folder.error()));
        else
            startMove(photos, *target.folder, target.is_other_drive);
        m_shared.redraw();
    }));
    m_workspace.services().workers->run(core::WorkKind::Load, [disk = m_workspace.services().disk, photos, folder, answer] {
        Target target{disk->realPath(folder)};
        if (target.folder)
            target.is_other_drive = std::ranges::any_of(photos, [&](const model::PhotoId & photo) {
                return !disk->isSameDrive(photo.path, *target.folder).value_or(true);
            });
        answer(std::move(target));
    });
}

void FileTasks::startMove(const Photos & photos, const fs::path & folder, bool is_other_drive)
{
    if (areNeeded(photos))
        return;
    Photos others = photos;
    std::erase_if(others, [&](const model::PhotoId & photo) { return isSamePath(photo.path.parent_path(), folder); });
    if (others.empty())
        return tell([count = photos.size()](const Texts & texts) { return texts.counted("files.already_there", count); });
    track(core::startMoving(m_workspace, others, folder), {folder, is_other_drive});
}

void FileTasks::askToRecycle(const Photos & photos)
{
    if (areNeeded(photos))
        return;
    if (!core::hasRecycleBin())
        return tell(simple("error.no_recycle_bin"));
    const auto recycle = [this, photos] {
        m_dialogs.close();
        track(core::startRecycling(m_workspace, photos), {});
    };
    std::vector<std::string_view> notes{withoutJpegs(photos).empty() ? "recycle.jpegs" : "recycle.others"};
    if (m_shared.chosenWithGroups().size() > photos.size())
        notes.push_back("recycle.only_top");
    m_dialogs.show([this, photos, recycle, notes](const Texts & texts) {
        std::vector<std::string> lines{namesOf(photos)};
        for (const std::string_view note : notes)
            lines.push_back(texts(note));
        return DialogContent{.title = texts.counted("recycle.title", photos.size()),
            .lines = std::move(lines),
            .buttons = {{.label = texts("button.recycle"), .action = recycle},
                {.label = texts("button.cancel"), .action = closing(), .is_default = true}},
            .cancel = closing()};
    });
    m_shared.redraw();
}

void FileTasks::askFolderName(const fs::path & parent)
{
    const auto question = std::make_shared<Question>();
    const auto create = [this, question, parent] {
        if (std::exchange(question->is_answered, true))
            return;
        question->problem = nullptr;
        core::createFolder(m_workspace, parent, m_dialogs.input(), ifAlive([this, question, number = m_dialogs.number()](
            const model::Result<fs::path> & folder) {
            question->is_answered = false;
            const bool is_open = m_dialogs.number() == number;
            if (folder)
            {
                if (is_open)
                    m_dialogs.close();
                m_explorer.goTo(*folder);
            }
            else if (is_open)
                question->problem = whyNoNewFolder(folder.error());
            else
                tell(whyNoNewFolder(folder.error()));
            m_shared.redraw();
        }));
        m_shared.redraw();
    };
    m_dialogs.show([this, question, create, place = core::toUtf8(parent)](const Texts & texts) {
        return DialogContent{.title = texts("new_folder.title"),
            .lines = {texts("new_folder.place", {{"folder", place}})},
            .problem = question->problem ? question->problem(texts) : std::string(),
            .buttons = {{.label = texts("button.create"), .action = create, .is_default = true,
                            .is_enabled = !question->is_answered},
                {.label = texts("button.cancel"), .action = closing()}},
            .cancel = closing()};
    }, std::string());
    m_shared.redraw();
}

void FileTasks::deleteFolder(const fs::path & folder)
{
    core::deleteEmptyFolder(m_workspace, folder, ifAlive([this, folder](const model::Result<void> & deleted) {
        if (deleted)
        {
            m_explorer.forget(folder);
            if (m_gallery.folder() && isInside(*m_gallery.folder(), folder) && m_shared.is_in_gallery())
                m_callbacks.show_folder(folder.parent_path());
        }
        else
            tell(couldNotDeleteFolder(folder, deleted.error()));
        m_shared.redraw();
    }));
}

bool FileTasks::canTidy() const
{
    return m_gallery.folder() && !m_gallery.isListing() && !m_gallery.isStopped();
}

void FileTasks::tidyJpegs()
{
    if (!canTidy())
        return;
    const fs::path folder = m_gallery.root().empty() ? *m_gallery.folder() : m_gallery.root();
    m_dialogs.show([this, name = folderLabel(folder)](const Texts & texts) {
        return DialogContent{.title = texts("tidy.title"),
            .lines = {texts("tidy.explanation"), texts("tidy.searching", {{"folder", name}})},
            .buttons = {{.label = texts("button.cancel"), .action = closing(), .is_default = true}},
            .cancel = closing()};
    });
    std::vector<fs::path> folders = m_gallery.readFolders();
    if (folders.empty())
        folders.push_back(folder);
    core::listPairedJpegs(m_workspace, std::move(folders), ifAlive([this, folder,
        number = m_dialogs.number()](model::Result<core::PairedJpegs> found) {
        if (m_dialogs.number() != number)
            return;
        if (found)
            return showPairs(std::move(*found));
        m_dialogs.close();
        tell(couldNotOpenFolder(folder, found.error()));
    }));
    m_shared.redraw();
}

void FileTasks::showPairs(core::PairedJpegs found)
{
    const std::vector<fs::path> sure = sureJpegs(found);
    const auto move = [this, sure] {
        m_dialogs.close();
        track(core::startMovingJpegs(m_workspace, sure, std::string(core::JPEG_SUBFOLDER)), {});
    };
    m_dialogs.show([this, found = std::move(found), count = sure.size(), move](const Texts & texts) {
        DialogContent content{.title = texts("tidy.title"),
            .lines = {texts("tidy.explanation")},
            .rows = describePairs(texts, found),
            .cancel = closing()};
        if (count > 0)
            content.buttons.push_back({.label = texts.counted("button.move_jpegs", count), .action = move});
        content.buttons.push_back({.label = texts(count > 0 ? "button.cancel" : "button.close"),
            .action = closing(),
            .is_default = true});
        return content;
    });
    m_shared.redraw();
}

void FileTasks::track(const model::Result<uint64_t> & started, Target target)
{
    if (!started)
        return tell(couldNotMove(started.error()));
    const core::Job * job = m_workspace.jobs().find(*started);
    m_progress.follow(*started, [this, folder = target.folder](const core::Job & job) { tell(describeResult(job, core::toUtf8(folder))); },
        {.has_dialog = target.is_other_drive || (job && job->items.size() > 1),
            .hint = target.is_other_drive ? "progress.other_drive" : ""});
}

void FileTasks::handle(const core::Event & event)
{
    if (event.type == core::EventType::PhotoMoved && !m_shared.is_in_gallery())
    {
        const int selected = m_gallery.current();
        const core::Document * document = m_editor.document();
        const bool is_open = m_editor.isFollowing() || (document && document->photo() == event.new_photo);
        if (is_open && (selected < 0 || m_gallery.photos()[size_t(selected)].stamp.path != event.new_photo.path))
            m_away = event.new_photo;
    }
    if (event.type == core::EventType::PhotoRemoved && !m_shared.is_in_gallery() && !m_editor.document() &&
        !m_editor.isFollowing() && m_editor.opening().empty())
    {
        if (m_gallery.positionOf(m_gallery.current()) >= 0)
            m_callbacks.open_photo(m_gallery.current());
        else
            m_callbacks.show_gallery();
    }
}

std::optional<int> FileTasks::neighbour(int step) const
{
    if (m_away && step > 0 && m_gallery.positionOf(m_gallery.current()) >= 0)
        return m_gallery.current();
    return m_gallery.neighbour(step);
}

void FileTasks::photoOpened()
{
    m_away.reset();
}

void FileTasks::describe(WindowContent & content) const
{
    const Texts & texts = m_ui.texts();
    if (const size_t count = m_gallery.hiddenJpegs(); count > 0)
        content.hidden_jpegs = texts.counted("gallery.jpegs_hidden", count);
    content.can_tidy = canTidy() && m_gallery.hasPairedJpegs();
    if (m_away && !m_shared.is_in_gallery())
        content.position.clear();
}
}
