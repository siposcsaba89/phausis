#include <app/touch_gallery.h>

#include <algorithm>
#include <app/dialogs.h>
#include <app/editor_menu.h>
#include <app/explorer.h>
#include <app/ui.h>
#include <core/file_changes.h>
#include <model/append.h>

namespace desktop
{
void TouchGallery::addActions(Actions & actions)
{
    actions.add("choose_photos", {.run = [this] { m_is_choosing ? stopChoosing() : startChoosing(); }, .is_on = [this] { return m_is_choosing; }});
}

void TouchGallery::startChoosing()
{
    if (!m_shared.is_in_gallery() || m_shared.is_large() || !m_shared.is_for_touch())
        return;
    m_is_choosing = true;
    m_list = m_shared.gallery.listNumber();
    m_shared.gallery.select(-1);
    m_shared.redraw();
}

void TouchGallery::stopChoosing()
{
    m_is_choosing = false;
    m_shared.gallery.select(-1);
    m_shared.redraw();
}

void TouchGallery::update()
{
    if (m_is_choosing && (m_list != m_shared.gallery.listNumber() || !m_shared.is_in_gallery() || !m_shared.is_for_touch()))
    {
        m_is_choosing = false;
        m_shared.redraw();
    }
}

void TouchGallery::tap(int photo)
{
    Gallery & gallery = m_shared.gallery;
    if (m_is_choosing)
        return gallery.toggle(photo);
    if (const PhotoGroup * group = gallery.groupOf(photo); group && !group->is_open)
        return gallery.toggleGroup(photo);
    gallery.select(photo);
    m_others.large.open();
}

void TouchGallery::hold(int photo)
{
    if (m_is_choosing && m_shared.gallery.selectedCount() > 0)
        return m_shared.gallery.selectTo(photo, true);
    startChoosing();
    m_shared.gallery.select(photo);
}

void TouchGallery::tapDay(const PhotoDay & day)
{
    Gallery & gallery = m_shared.gallery;
    if (!m_is_choosing || !std::ranges::contains(gallery.days(), day))
        return;
    const auto first = gallery.entries().begin() + day.first;
    const std::vector<int> photos(first, first + day.count);
    const bool are_chosen = std::ranges::all_of(photos, [&](int photo) { return gallery.isSelected(photo); });
    for (const int photo : photos)
        if (gallery.isSelected(photo) == are_chosen)
            gallery.toggle(photo);
}

void TouchGallery::tapGroup(int photo, GroupClick click)
{
    if (click == GroupClick::Close)
        return m_shared.gallery.toggleGroup(photo);
    if (click == GroupClick::FindSharpest)
        return m_others.groups.findSharpest(photo);
    if (m_is_choosing)
        return;
    if (click == GroupClick::TakeApart)
        return m_shared.gallery.takeGroupApart(photo);
    m_shared.gallery.select(photo);
    m_shared.actions.run("side_by_side");
}

bool TouchGallery::closeSearch()
{
    if (!m_shared.is_for_touch() || (!m_is_searching && m_shared.gallery.searchText().empty()))
        return false;
    m_is_searching = false;
    m_shared.ui.leaveTextField();
    m_shared.gallery.search({});
    m_shared.redraw();
    return true;
}

bool TouchGallery::goBack()
{
    if (m_shared.explorer.isInfoShown())
        m_shared.explorer.toggleInfo();
    else if (m_is_choosing)
        stopChoosing();
    else if (m_shared.explorer.isShown())
        m_shared.explorer.toggle();
    else
        return closeSearch();
    m_shared.redraw();
    return true;
}

void TouchGallery::describe(WindowContent & content) const
{
    if (!m_shared.is_for_touch())
        return;
    const Gallery & gallery = m_shared.gallery;
    content.is_choosing = m_is_choosing;
    content.is_searching = m_is_searching || !gallery.searchText().empty();
    if (!m_is_choosing)
        return;
    content.chosen_count = int(gallery.selectedCount());
    content.chosen_text = content.selection.empty() ? m_shared.texts.counted("gallery.selected", gallery.selectedCount()) : content.selection;
}

bool TouchGallery::openList(std::string_view name, Rml::Element & button)
{
    std::vector<MenuItem> items = menuOf(name, button);
    if (items.empty())
        return false;
    m_shared.dialogs.showList(button, std::move(items));
    return true;
}

std::vector<MenuItem> TouchGallery::menuOf(std::string_view name, Rml::Element & button)
{
    const Texts & texts = m_shared.texts;
    std::vector<MenuItem> items;
    const auto add = [&](std::initializer_list<std::pair<Action, std::string_view>> actions) {
        bool starts_group = !items.empty();
        for (const auto & [action, label] : actions)
        {
            items.push_back(menuItemOf(m_shared, action, texts(label)));
            items.back().starts_group = std::exchange(starts_group, false);
        }
    };
    const bool can_recycle = core::hasRecycleBin();
    const Shared::Photos photos = m_shared.chosenPhotos(), with_groups = m_shared.chosenWithGroups();
    const bool has_raw = !withoutJpegs(with_groups).empty(), can_paste = has_raw && m_others.settings.canPaste();
    if (name == "gallery_more")
    {
        add({{"undo", "touch.undo"}, {"redo", "touch.redo"}});
        add({{"open_photo", "gallery.open_photo"}, {"tidy_jpegs", "menu.tidy"}, {"screen_colours", "screen.title"}});
        add({{"settings", "touch.settings"}, {"open_manual", "help.manual"}, {"problem_report", "help.report"}});
    }
    else if (name == "large_more")
    {
        const PhotoGroup * group = m_shared.gallery.groupOf(m_shared.gallery.current());
        if (group)
        {
            add({{"side_by_side", "menu.side_by_side"}});
            items.push_back({.label = texts(group->is_open ? "menu.close_group" : "menu.open_group"),
                .action = [this] { m_shared.actions.run("toggle_group"); }});
        }
        add({{"undo", "touch.undo"}, {"redo", "touch.redo"}});
        add({{"copy_settings", "menu.copy_settings"}, {"paste_settings", "menu.paste_settings"}});
        items[items.size() - 2].is_enabled = has_raw;
        items.back().is_enabled = can_paste;
        const Rml::Vector2f place = button.GetAbsoluteOffset(Rml::BoxArea::Border);
        items.push_back({.label = texts("menu.presets"), .action = [this, place] { m_others.presets.showMenu({place.x, place.y}); },
            .is_enabled = has_raw});
        items.push_back(menuItemOf(m_shared, "export", texts("menu.export")));
        items.back().is_enabled = has_raw;
        add({{"toggle_info", "touch.info"}, {"toggle_filmstrip", "touch.filmstrip"}});
        add({{"rename", "menu.rename"}, {"recycle", "menu.recycle"}});
        items.back().is_enabled = can_recycle;
    }
    else if (name == "chosen_more")
    {
        const bool has_some = !photos.empty();
        add({{"undo", "touch.undo"}, {"redo", "touch.redo"}});
        add({{"copy_settings", "menu.copy_settings"}, {"choose_settings", "menu.choose_settings"}});
        items[items.size() - 2].is_enabled = has_raw && photos.size() == 1;
        items.back().is_enabled = can_paste;
        items.push_back({.label = texts("menu.reset_settings"),
            .action = [this, with_groups] { m_others.settings.run(SettingsAction::Reset, with_groups); }, .is_enabled = has_raw});
        add({{"rename", "menu.rename"}});
        items.back().is_enabled = has_some;
        items.push_back({.label = texts("menu.move"), .action = [this, photos] { m_others.files.askTarget(photos); }, .is_enabled = has_some});
        add({{"recycle", "menu.recycle"}});
        items.back().is_enabled = has_some && can_recycle;
        add({{"toggle_info", "touch.info"}});
        items.back().is_enabled = photos.size() == 1;
    }
    return items;
}
}
