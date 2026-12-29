#include <app/group_tasks.h>

#include <algorithm>
#include <app/ui.h>
#include <logic/gallery.h>
#include <logic/messages.h>

namespace desktop
{
namespace
{
constexpr int PAUSES[] = {1, 2, 5};
}

void GroupTasks::addActions(Actions & actions)
{
    actions.add("group_photos", {.run = [this] { toggleAll(); },
        .is_on = [this] { return m_shared.gallery.grouping().is_on; },
        .is_enabled = [this] { return m_shared.gallery.sorting().by == SortBy::Time; }});
    actions.add("toggle_group", {[this] { toggleCurrent(); }});
    actions.add("ungroup", {[this] { m_shared.gallery.takeGroupApart(m_shared.gallery.current()); }});
}

void GroupTasks::toggleAll()
{
    if (m_shared.gallery.sorting().by != SortBy::Time)
        return m_shared.tell(simple("groups.only_by_time"));
    PhotoGrouping grouping = m_shared.gallery.grouping();
    grouping.is_on = !grouping.is_on;
    m_shared.gallery.group(grouping);
}

void GroupTasks::toggleCurrent()
{
    Gallery & gallery = m_shared.gallery;
    if (!gallery.groupOf(gallery.current()))
        return m_shared.tell(simple(gallery.sorting().by != SortBy::Time ? "groups.only_by_time" :
            gallery.grouping().is_on ? "groups.no_group" : "groups.off"));
    gallery.toggleGroup(gallery.current());
    m_shared.ui.gallery().showCursor();
}

void GroupTasks::findSharpest(int photo)
{
    if (const PhotoGroup * group = m_shared.gallery.groupOf(photo); group && !m_sharpness.isRunning())
        m_sharpness.start(group->photos);
}

void GroupTasks::clickNumber(int photo)
{
    Gallery & gallery = m_shared.gallery;
    const PhotoGroup * group = gallery.groupOf(photo);
    if (!group)
        return;
    if (group->is_open)
        return gallery.selectGroup(photo);
    gallery.visit(photo);
    gallery.toggleGroup(photo);
}

std::vector<MenuItem> GroupTasks::menuItems() const
{
    const PhotoGroup * group = m_shared.gallery.groupOf(m_shared.gallery.current());
    if (!group)
        return {};
    const Texts & texts = m_shared.texts;
    std::vector<MenuItem> items{{.label = texts(group->is_open ? "menu.close_group" : "menu.open_group"),
                .action = [this] { m_shared.actions.run("toggle_group"); },
                .keys = m_shared.keyOf("toggle_group"),
                .starts_group = true},
        {.label = texts("menu.ungroup"), .action = [this] { m_shared.actions.run("ungroup"); }, .keys = m_shared.keyOf("ungroup")}};
    if (!m_shared.is_large() && !m_sharpness.isRunning() && !m_shared.gallery.unmeasured(group->photos).empty())
        items.push_back({.label = texts("menu.find_sharpest"), .action = [this, photos = group->photos] { m_sharpness.start(photos); }});
    return items;
}

std::vector<DialogField> GroupTasks::settings(const Texts & texts)
{
    const auto seconds = [&texts](int64_t count) { return texts.counted("groups.seconds", uint64_t(count)); };
    const std::chrono::seconds chosen = m_shared.gallery.grouping().longest_pause;
    return {{.label = texts("groups.pause"), .note = texts("groups.pause_note"),
        .choice = seconds(chosen.count()),
        .list = [this, seconds, chosen] {
            std::vector<MenuItem> items;
            for (const int pause : PAUSES)
                items.push_back({.label = seconds(pause),
                    .action = [this, pause] {
                        PhotoGrouping grouping = m_shared.gallery.grouping();
                        grouping.longest_pause = std::chrono::seconds(pause);
                        m_shared.gallery.group(grouping);
                    },
                    .is_chosen = chosen.count() == pause});
            return items;
        }}};
}

void GroupTasks::describe(WindowContent & content) const
{
    const Gallery & gallery = m_shared.gallery;
    if (!gallery.grouping().is_on)
        return;
    const Texts & texts = m_shared.texts;
    const size_t entries = gallery.selection().size(), all = gallery.selectionWithGroups().size();
    if (all > entries)
        content.selection = texts.counted("groups.selected", entries, {{"all", texts.count(all)}});
    const PhotoGroup * group = m_shared.is_large() ? gallery.groupOf(gallery.current()) : nullptr;
    if (!group)
        return;
    const std::string count = texts.count(group->photos.size());
    const auto place = std::ranges::find(group->photos, gallery.current()) - group->photos.begin();
    content.large_group_open = group->is_open;
    content.large_group = group->is_open ? texts("large.position", {{"number", texts.count(uint64_t(place) + 1)}, {"count", count}}) : count;
}
}
