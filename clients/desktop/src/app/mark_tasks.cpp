#include "app/mark_tasks.h"

#include <algorithm>
#include "app/change_steps.h"
#include "logic/messages.h"

namespace desktop
{
MarkTasks::MarkTasks(const Shared & shared) : m_shared(shared)
{
}

void MarkTasks::addActions(Actions & actions)
{
    const auto mark = [this](core::MarkPatch patch) {
        return Actions::Behaviour{[this, patch] { set(m_shared.chosenPhotos(), patch); }};
    };
    actions.add("rate_0", mark({.rating = 0}));
    actions.add("rate_1", mark({.rating = 1}));
    actions.add("rate_2", mark({.rating = 2}));
    actions.add("rate_3", mark({.rating = 3}));
    actions.add("rate_4", mark({.rating = 4}));
    actions.add("rate_5", mark({.rating = 5}));
    actions.add("pick", mark({.flag = core::Flag::Picked}));
    actions.add("reject", mark({.flag = core::Flag::Rejected}));
    actions.add("unflag", mark({.flag = core::Flag::None}));
    const auto toggle = [this](core::Flag flag) {
        return Actions::Behaviour{.run = [this, flag] {
                set(m_shared.chosenPhotos(), {.flag = shownFlag() == flag ? core::Flag::None : flag});
            },
            .is_on = [this, flag] { return shownFlag() == flag; },
            .is_enabled = [this] { return m_shared.editor.document() && m_shared.editor.saveState() != SaveState::ViewOnly; }};
    };
    actions.add("toggle_pick", toggle(core::Flag::Picked));
    actions.add("toggle_reject", toggle(core::Flag::Rejected));
}

void MarkTasks::clickStar(int photo, int star)
{
    const Gallery & gallery = m_shared.gallery;
    if (gallery.positionOf(photo) < 0)
        return;
    const GalleryPhoto & clicked = gallery.photos()[size_t(photo)];
    const Photos photos = gallery.isSelected(photo) ? m_shared.chosenPhotos() : Photos{{clicked.stamp.path}};
    set(photos, {.rating = star == clicked.mark.rating ? 0 : star});
}

void MarkTasks::clickStar(int star)
{
    if (m_shared.is_in_gallery())
        return clickStar(m_shared.gallery.current(), star);
    if (const core::Document * document = m_shared.editor.document())
        set(m_shared.currentPhoto(), {.rating = star == document->mark().rating ? 0 : star});
}

core::Flag MarkTasks::shownFlag() const
{
    const Gallery & gallery = m_shared.gallery;
    if (m_shared.is_in_gallery())
        return gallery.positionOf(gallery.current()) < 0 ? core::Flag::None :
            gallery.photos()[size_t(gallery.current())].mark.flag;
    return m_shared.editor.document() ? m_shared.editor.document()->mark().flag : core::Flag::None;
}

void MarkTasks::set(const Photos & photos, const core::MarkPatch & patch)
{
    if (photos.empty() || m_shared.editor.isChanging())
        return;
    ChangeSteps & steps = m_shared.steps;
    steps.add([this, &steps, photos, patch] {
        const model::Result<uint64_t> number = core::startMarking(m_shared.workspace, photos, patch);
        if (!number)
            return steps.end();
        steps.follow(*number, [&steps](const core::Job & job) {
            const bool changed = std::ranges::any_of(job.items, [](const core::JobItem & item) {
                return item.result && *item.result && (*item.result)->changed;
            });
            if (changed)
                steps.remember(job.group, [](const core::Job & step, bool back) {
                    return describeChange(step, back ? "settings.undone" : "settings.redone");
                });
            return describeChange(job, {});
        });
    });
    m_shared.on_mark(patch);
}
}
