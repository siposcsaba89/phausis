#include "app/file_tasks.h"

#include <algorithm>
#include <utility>
#include <core/file_system.h>
#include <core/jpeg_pairs.h>
#include <core/folder_changes.h>
#include "logic/file_messages.h"
#include "logic/messages.h"
#include "system/file_browser.h"

namespace fs = std::filesystem;

namespace desktop
{
namespace
{
bool isInside(const fs::path & path, const fs::path & folder)
{
    for (fs::path around = path; ; around = around.parent_path())
    {
        if (isSamePath(around, folder))
            return true;
        if (!around.has_relative_path())
            return false;
    }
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

FileTasks::FileTasks(core::Workspace & workspace, Ui & ui, Dialogs & dialogs, JobProgress & progress, ChangeSteps & steps,
    Gallery & gallery, Explorer & explorer, Editor & editor, Callbacks callbacks) :
    m_workspace(workspace),
    m_ui(ui),
    m_dialogs(dialogs),
    m_progress(progress),
    m_steps(steps),
    m_gallery(gallery),
    m_explorer(explorer),
    m_editor(editor),
    m_callbacks(std::move(callbacks)),
    m_subscription(workspace.subscribe([this](const core::Event & event) { handle(event); }))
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

std::function<void()> FileTasks::closing()
{
    return [this] { m_dialogs.close(); };
}

FileTasks::Photos FileTasks::chosenPhotos() const
{
    if (!m_callbacks.is_in_gallery())
        return currentPhoto();
    Photos photos;
    for (const int photo : m_gallery.selection())
        photos.push_back({m_gallery.photos()[size_t(photo)].stamp.path});
    return photos;
}

FileTasks::Photos FileTasks::currentPhoto() const
{
    if (m_callbacks.is_in_gallery())
    {
        const int photo = m_gallery.current();
        return m_gallery.positionOf(photo) < 0 ? Photos() : Photos{{m_gallery.photos()[size_t(photo)].stamp.path}};
    }
    const core::Document * document = m_editor.document();
    return document && m_editor.opening().empty() ? Photos{document->photo()} : Photos();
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
    return m_callbacks.is_in_gallery() && m_explorer.settings().folders_shown && m_explorer.view().hasFocus();
}

void FileTasks::addActions(Actions & actions)
{
    const auto add = [&](Action action, void (FileTasks::*task)(), std::function<bool()> is_enabled = nullptr) {
        actions.add(action, {.run = [this, task] {
            if (!m_callbacks.is_in_gallery())
                m_callbacks.leave_crop();
            m_editor.finishKeys();
            (this->*task)();
        }, .is_enabled = std::move(is_enabled)});
    };
    add("rename", &FileTasks::rename);
    add("recycle", &FileTasks::recycle);
    add("menu", &FileTasks::openMenuByKey);
    add("new_folder", &FileTasks::makeFolder, [this] { return chosenFolder().has_value(); });
    actions.add("collapse_folders", {[this] { collapseFolders(); }});
    actions.add("tidy_jpegs", {[this] { tidyJpegs(); }});
}

void FileTasks::rename()
{
    const Photos photos = m_editor.isChanging() || isInTree() ? Photos() : chosenPhotos();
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
    if (const Photos photos = chosenPhotos(); !photos.empty())
        askToRecycle(photos);
}

void FileTasks::makeFolder()
{
    if (const auto folder = chosenFolder(); folder && m_callbacks.is_in_gallery())
        askFolderName(*folder);
}

void FileTasks::collapseFolders()
{
    m_explorer.tree().collapse();
    m_callbacks.on_change();
}

void FileTasks::openMenu(Rml::Element * element, model::Point place)
{
    if (m_editor.isChanging())
        return;
    if (!m_callbacks.is_in_gallery())
    {
        if (element && element->GetId() == "photo")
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
    Rml::Element * element = m_callbacks.is_in_gallery() ? m_ui.gallery().elementOf(m_gallery.current()) :
        m_ui.document().GetElementById("photo");
    if (element)
        showPhotoMenu(middleOf(*element));
}

void FileTasks::showPhotoMenu(model::Point place)
{
    m_editor.finishKeys();
    const Photos photos = chosenPhotos();
    if (photos.empty() || m_editor.isChanging())
        return;
    const Texts & texts = m_ui.texts();
    std::vector<MenuItem> items;
    if (m_callbacks.is_in_gallery())
        items.push_back({.label = texts("menu.open"),
            .action = [this, photo = m_gallery.current(), list = m_gallery.listNumber()] {
                if (list == m_gallery.listNumber())
                    m_callbacks.open_photo(photo);
            },
            .keys = texts("menu.key_enter")});
    const Photos current = currentPhoto();
    const auto settings = [&](std::string_view label, SettingsAction action, const Photos & of, const char * keys, bool is_enabled) {
        items.push_back({.label = texts(label),
            .action = [this, action, of] { m_callbacks.change_settings(action, of); },
            .keys = keys,
            .starts_group = action == SettingsAction::Copy && !items.empty(),
            .is_enabled = is_enabled});
    };
    const bool has_raw = !withoutJpegs(photos).empty();
    const bool can_paste = has_raw && m_callbacks.can_paste();
    settings("menu.copy_settings", SettingsAction::Copy, current, "Ctrl+C", !withoutJpegs(current).empty());
    settings("menu.paste_settings", SettingsAction::Paste, photos, "Ctrl+V", can_paste);
    settings("menu.choose_settings", SettingsAction::Choose, photos, "Ctrl+Shift+V", can_paste);
    settings("menu.reset_settings", SettingsAction::Reset, photos, "", has_raw);
    items.push_back({.label = texts("menu.presets"), .action = [this, place] { m_callbacks.show_presets(place); },
        .is_enabled = has_raw});
    items.push_back({.label = texts("menu.stars"), .action = [this, photos, place] { showRatingMenu(photos, place); },
        .keys = "0\u20135", .starts_group = true});
    const auto flag = [&](std::string_view label, core::Flag value, const char * key) {
        items.push_back({.label = texts(label),
            .action = [this, photos, value] { m_callbacks.mark_photos(photos, {.flag = value}); },
            .keys = key});
    };
    flag("menu.pick", core::Flag::Picked, "P");
    flag("menu.reject", core::Flag::Rejected, "X");
    flag("menu.no_flag", core::Flag::None, "U");
    items.push_back({.label = texts("menu.export"), .action = [this, photos] { m_callbacks.export_photos(photos); },
        .keys = "Ctrl+E", .starts_group = true, .is_enabled = has_raw});
    items.push_back({.label = texts("menu.show_in_explorer"),
        .action = [this, current] { showInExplorer(current.front().path, false); }});
    items.push_back({.label = texts("menu.rename"), 
        .action = [this, current, is_group = photos.size() > 1] { is_group ? askNames() : askName(current.front()); },
        .keys = "F2",
        .starts_group = true});
    items.push_back({.label = texts("menu.move"), .action = [this, photos] { askTarget(photos); }});
    items.push_back({.label = texts("menu.recycle"),
        .action = [this, photos] { askToRecycle(photos); },
        .keys = texts("menu.key_delete"),
        .starts_group = true});
    m_dialogs.showMenu(std::move(items), place);
    m_callbacks.on_change();
}

void FileTasks::showRatingMenu(const Photos & photos, model::Point place)
{
    std::vector<MenuItem> items;
    for (int rating = core::Mark::MAX_RATING; rating >= 0; --rating)
        items.push_back({.label = rating > 0 ? m_ui.texts().counted("menu.rate", uint64_t(rating)) : m_ui.texts()("menu.no_stars"),
            .action = [this, photos, rating] { m_callbacks.mark_photos(photos, {.rating = rating}); },
            .keys = std::to_string(rating)});
    m_dialogs.showMenu(std::move(items), place);
    m_callbacks.on_change();
}

void FileTasks::showFolderMenu(const FolderRow & row, model::Point place)
{
    const Texts & texts = m_ui.texts();
    const fs::path folder = row.path;
    const bool is_favourite = std::ranges::any_of(m_explorer.tree().favourites(), [&](const fs::path & other) {
        return isSamePath(other, folder);
    });
    std::vector<MenuItem> items{
        {.label = texts("menu.new_folder"), .action = [this, folder] { askFolderName(folder); }, .keys = "Ctrl+Shift+N"},
        {.label = texts("menu.show_in_explorer"), .action = [this, folder] { showInExplorer(folder, true); }},
        {.label = texts(is_favourite ? "menu.remove_favourite" : "menu.add_favourite"),
            .action = [this, folder] {
                m_explorer.tree().toggleFavourite(folder);
                m_callbacks.on_change();
            }}};
    if (row.is_shown)
        items.push_back({.label = texts("menu.tidy"), .action = [this] { tidyJpegs(); }});
    items.push_back({.label = texts("menu.collapse"), .action = [this] { collapseFolders(); }, .starts_group = true});
    if (folder.has_relative_path())
        items.push_back({.label = texts("menu.delete_folder"),
            .action = [this, folder] { deleteFolder(folder); },
            .keys = texts("menu.key_delete"),
            .starts_group = true});
    m_dialogs.showMenu(std::move(items), place);
    m_callbacks.on_change();
}

void FileTasks::showInExplorer(const fs::path & path, bool is_folder)
{
    m_workspace.services().workers->run(core::WorkKind::Load, [path, is_folder] {
        is_folder ? system::showFolder(path) : system::showFile(path);
    });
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
        m_callbacks.on_change();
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
    m_callbacks.on_change();
}

void FileTasks::askNames()
{
    std::vector<core::PhotoToName> photos;
    for (const int index : m_gallery.selection())
    {
        const GalleryPhoto & photo = m_gallery.photos()[size_t(index)];
        photos.push_back({{photo.stamp.path}, photo.capture_time});
    }
    m_callbacks.rename_photos(std::move(photos));
}

void FileTasks::askTarget(const Photos & photos)
{
    m_callbacks.choose_folder(photos.front().path.parent_path(), ifAlive([this, photos](const fs::path & folder) {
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
        m_callbacks.on_change();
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
    Photos others = photos;
    std::erase_if(others, [&](const model::PhotoId & photo) { return isSamePath(photo.path.parent_path(), folder); });
    if (others.empty())
        return tell([count = photos.size()](const Texts & texts) { return texts.counted("files.already_there", count); });
    track(core::startMoving(m_workspace, others, folder), {folder, is_other_drive});
}

void FileTasks::askToRecycle(const Photos & photos)
{
    const auto recycle = [this, photos] {
        m_dialogs.close();
        track(core::startRecycling(m_workspace, photos), {});
    };
    m_dialogs.show([this, photos, recycle](const Texts & texts) {
        return DialogContent{.title = texts.counted("recycle.title", photos.size()),
            .lines = {namesOf(photos), texts(withoutJpegs(photos).empty() ? "recycle.jpegs" : "recycle.others")},
            .buttons = {{.label = texts("button.recycle"), .action = recycle},
                {.label = texts("button.cancel"), .action = closing(), .is_default = true}},
            .cancel = closing()};
    });
    m_callbacks.on_change();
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
            m_callbacks.on_change();
        }));
        m_callbacks.on_change();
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
    m_callbacks.on_change();
}

void FileTasks::deleteFolder(const fs::path & folder)
{
    core::deleteEmptyFolder(m_workspace, folder, ifAlive([this, folder](const model::Result<void> & deleted) {
        if (deleted)
        {
            m_explorer.forget(folder);
            if (m_gallery.folder() && isInside(*m_gallery.folder(), folder) && m_callbacks.is_in_gallery())
                m_callbacks.show_folder(folder.parent_path());
        }
        else
            tell(couldNotDeleteFolder(folder, deleted.error()));
        m_callbacks.on_change();
    }));
}

void FileTasks::tidyJpegs()
{
    if (!m_gallery.folder())
        return;
    const fs::path folder = m_gallery.root().empty() ? *m_gallery.folder() : m_gallery.root();
    m_dialogs.show([this, name = folderLabel(folder)](const Texts & texts) {
        return DialogContent{.title = texts("tidy.title"),
            .lines = {texts("tidy.explanation"), texts("tidy.searching", {{"folder", name}})},
            .buttons = {{.label = texts("button.cancel"), .action = closing(), .is_default = true}},
            .cancel = closing()};
    });
    core::listPairedJpegs(m_workspace, folder, m_gallery.hasSubfolders(), ifAlive([this, folder,
        number = m_dialogs.number()](model::Result<core::PairedJpegs> found) {
        if (m_dialogs.number() != number)
            return;
        if (found)
            return showPairs(std::move(*found));
        m_dialogs.close();
        tell(couldNotOpenFolder(folder, found.error()));
    }));
    m_callbacks.on_change();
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
    m_callbacks.on_change();
}

void FileTasks::track(const model::Result<uint64_t> & started, Target target)
{
    if (!started)
        return tell(couldNotMove(started.error()));
    const core::Job * job = m_workspace.jobs().find(*started);
    m_progress.follow(*started, [this, folder = target.folder](const core::Job & job) { tell(describeResult(job, folder)); },
        {.has_dialog = target.is_other_drive || (job && job->items.size() > 1),
            .hint = target.is_other_drive ? "progress.other_drive" : ""});
}

void FileTasks::handle(const core::Event & event)
{
    if (event.type == core::EventType::PhotoMoved && !m_callbacks.is_in_gallery())
    {
        const int selected = m_gallery.current();
        const core::Document * document = m_editor.document();
        const bool is_open = m_editor.isFollowing() || (document && document->photo() == event.new_photo);
        if (is_open && (selected < 0 || m_gallery.photos()[size_t(selected)].stamp.path != event.new_photo.path))
            m_away = event.new_photo;
    }
    if (event.type == core::EventType::PhotoRemoved && !m_callbacks.is_in_gallery() && !m_editor.document() &&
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
    content.can_tidy = m_gallery.hasPairedJpegs();
    if (m_away && !m_callbacks.is_in_gallery())
        content.position.clear();
}
}
