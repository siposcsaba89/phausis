#include "logic/editor.h"

#include <algorithm>
#include <chrono>
#include <mutex>
#include <set>
#include <utility>
#include <core/commands.h>
#include <core/edit_rules.h>
#include <core/file_system.h>
#include <core/photo_profiles.h>
#include <core/spots.h>
#include <log/log.h>
#include "logic/controls.h"
#include "logic/messages.h"
#include "logic/window_content.h"

namespace desktop
{
namespace
{
void noteOpened(const core::Document & document, std::chrono::steady_clock::time_point start)
{
    const model::PhotoInfo & info = document.info();
    const model::Size size = photoSize(document);
    logging::info("Photo {} opened: {}, {} x {}, {:.0f} ms", logging::quoted(document.photo().path), info.metadata.model,
        size.width, size.height,
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
}

/// Null for what is not a number.
const core::NumberRange * rangeOf(const SliderTarget & target)
{
    const core::ParamInfo * info = target.local ? &target.local->info : core::findParam(target.id);
    return info ? desktop::rangeOf(*info) : nullptr;
}
}

struct Editor::Link
{
    std::mutex mutex;
    Editor * editor;

    explicit Link(Editor * editor) : editor(editor) {}

    void post(std::function<void(Editor &)> function)
    {
        const std::lock_guard lock(mutex);
        if (!editor)
            return;
        editor->m_workspace.post([link = editor->m_link, function = std::move(function)] {
            if (link->editor)
                function(*link->editor);
        });
    }
};

Editor::Editor(core::Workspace & workspace, std::shared_ptr<core::Workers> workers, std::function<void()> on_change) :
    m_workspace(workspace),
    m_workers(std::move(workers)),
    m_on_change(std::move(on_change)),
    m_link(std::make_shared<Link>(this))
{
    m_subscription = m_workspace.subscribe([this](const core::Event & event) { handle(event); });
}

Editor::~Editor()
{
    {
        const std::lock_guard lock(m_link->mutex);
        m_link->editor = nullptr;
    }
    m_workspace.unsubscribe(m_subscription);
    for (const auto & session : {m_change ? m_change->session : nullptr, m_committing})
        if (session)
            session->cancel();
}

void Editor::open(const std::filesystem::path & file)
{
    const uint64_t number = ++m_open_number;
    m_opening = core::toUtf8(file.filename());
    m_loading.reset();
    m_notice = nullptr;
    m_workers->run(core::WorkKind::Load, [link = m_link, disk = m_workspace.services().disk, file, number] {
        link->post([number, real = disk->realPath(file)](Editor & editor) {
            if (number != editor.m_open_number)
                return;
            if (real)
                editor.load(number, {*real});
            else
                editor.failOpen({real.error().code == model::ErrorCode::AccessDenied ? model::ErrorCode::AccessDenied :
                    model::ErrorCode::NotFound, real.error().message});
        });
    });
    m_on_change();
}

std::function<void(std::function<void(Editor &)>)> Editor::later()
{
    return [link = m_link](std::function<void(Editor &)> function) { link->post(std::move(function)); };
}

void Editor::load(uint64_t number, const model::PhotoId & photo)
{
    m_loading = photo;
    core::load(m_workspace, photo, [link = m_link, number, photo, start = std::chrono::steady_clock::now()](const auto & result) {
        if (!link->editor || number != link->editor->m_open_number)
            return;
        Editor & editor = *link->editor;
        if (!result)
            return editor.failOpen(result.error());
        if (editor.isToolOpen())
            editor.commitTool();
        else
            editor.cancelChange();
        editor.m_photo = photo;
        editor.m_is_following = false;
        ++editor.m_photo_number;
        editor.m_loading.reset();
        editor.m_opening.clear();
        noteOpened(*editor.document(), start);
        editor.tellNotApplied();
        editor.tellApproximateColours();
        editor.m_on_change();
    });
}

void Editor::tellNotApplied()
{
    const std::vector<std::string> & names = document()->info().not_applied;
    if (!names.empty())
        m_notice = m_notice ? joined({m_notice, correctionsNotApplied(names)}) : correctionsNotApplied(names);
}

void Editor::tellApproximateColours()
{
    const model::PhotoInfo & info = document()->info();
    const bool is_shown = info.colours_are_approximate && document()->state()->profile == core::APPROXIMATE_PROFILE;
    if (!is_shown || m_notice || !m_told_approximate.insert(info.metadata.model).second)
        return;
    m_notice = simple("notice.approximate_colours");
}

void Editor::failOpen(const model::Error & error)
{
    m_notice = couldNotOpen(m_opening, error);
    m_opening.clear();
    m_loading.reset();
    m_on_change();
}

const core::Document * Editor::document() const
{
    return m_photo ? m_workspace.find(*m_photo) : nullptr;
}

uint64_t Editor::photoNumber() const
{
    return m_photo_number;
}

bool Editor::isFollowing() const
{
    return m_is_following;
}

std::shared_ptr<const model::EditState> Editor::shownState() const
{
    if (m_change)
        return m_change->session->preview();
    if (m_committing && m_committing->isOpen())
        return m_committing->preview();
    const core::Document * photo = document();
    return photo ? photo->state() : nullptr;
}

std::optional<float> Editor::valueOf(const SliderTarget & target) const
{
    const auto state = shownState();
    if (!state)
        return std::nullopt;
    if (!target.local)
        return std::get<float>(core::currentValue(*state, target.id, document()->profiles()));
    return target.gradient < state->local_adjustments.size() ? target.local->valueOf(state->local_adjustments[target.gradient]) : std::nullopt;
}

void Editor::setInChange(const SliderTarget & target, float value)
{
    if (!target.local)
        return setInChange(target.id, model::ParamValue(value));
    model::LocalAdjustments gradients = shownState()->local_adjustments;
    target.local->set(gradients[target.gradient], value);
    setInChange(target.id, model::ParamValue(std::move(gradients)));
}

bool Editor::beginSlider(const SliderTarget & target, bool by_key)
{
    if (!(target.local ? beginGradient(target.gradient, by_key) : begin(target.id, by_key)))
        return false;
    m_change->target = target;
    return true;
}

void Editor::pressSlider(SliderTarget target, float pointer, float half_thumb)
{
    const core::NumberRange * range = rangeOf(target);
    const std::optional<float> value = range ? valueOf(target) : std::nullopt;
    if (!value || !beginSlider(target, false))
        return;
    const float grab = positionOf(*range, *value) - pointer;
    if (std::abs(grab) <= half_thumb)
        m_change->grab = grab;
    else
        moveSlider(pointer);
}

void Editor::moveSlider(float pointer)
{
    if (!isChanging() || m_change->by_key)
        return;
    const SliderTarget target = *m_change->target;
    const core::NumberRange * range = rangeOf(target);
    const std::optional<float> old = range ? valueOf(target) : std::nullopt;
    if (!old)
        return;
    if (const float value = valueAt(*range, pointer + m_change->grab); value != *old)
        setInChange(target, value);
}

void Editor::releaseSlider()
{
    if (isChanging() && !m_change->by_key)
        commitChange();
}

void Editor::stepByKey(SliderTarget target, int direction)
{
    const core::NumberRange * range = rangeOf(target);
    if (!range || !valueOf(target))
        return;
    if (isChanging() && m_change->by_key && m_change->target != target)
        commitChange();
    if (!isChanging() && !beginSlider(target, true))
        return;
    if (!m_change->by_key)
        return;
    if (const std::optional<float> value = valueOf(target))
        setInChange(target, nextValue(*range, *value, direction));
}

void Editor::finishKeys()
{
    if (isChanging() && m_change->by_key)
        commitChange();
}

void Editor::cancelChange()
{
    if (!isChanging())
        return;
    if (m_change->tool)
        m_change->target.reset();
    else
        m_change.reset();
    m_on_change();
}

bool Editor::isChanging() const
{
    return m_change && m_change->target;
}

bool Editor::beginTool(core::Operation operation, std::vector<model::ParamId> settings)
{
    if (isToolOpen())
        commitTool();
    m_change.reset();
    auto session = beginSession(operation);
    if (!session)
        return false;
    m_change = Change{.session = std::move(session), .tool = Tool{operation, std::move(settings)}};
    return true;
}

bool Editor::isToolOpen() const
{
    return m_change && m_change->tool;
}

bool Editor::isInTool(model::ParamId id) const
{
    return isToolOpen() && std::ranges::contains(m_change->tool->settings, id);
}

const model::EditPatch & Editor::toolPatch() const
{
    return m_change->session->patch();
}

void Editor::setToolPatch(const model::EditPatch & patch)
{
    auto session = beginSession(m_change->tool->operation);
    if (!session)
        return;
    m_change->target.reset();
    m_change->session = std::move(session);
    for (const auto & [id, value] : patch.values)
        setInChange(id, value);
    m_on_change();
}

void Editor::commitTool()
{
    const std::shared_ptr<core::EditSession> session = std::move(m_change->session);
    m_change.reset();
    commit(session, report(couldNotChange, true));
    m_on_change();
}

void Editor::cancelTool()
{
    m_change.reset();
    m_on_change();
}

void Editor::set(model::ParamId id, model::ParamValue value)
{
    if (isInTool(id))
        return setInChange(id, std::move(value));
    if (!m_photo)
        return;
    core::apply(m_workspace, *m_photo, {{{id, std::move(value)}}}, id, core::Actor::User, report(couldNotChange));
}

void Editor::pickWhiteBalance(uint64_t revision, model::Point point, float radius)
{
    if (m_photo)
        core::setWhiteBalanceFromPoint(m_workspace, *m_photo, revision, point, radius, core::Actor::User,
            report(couldNotPickWhite));
}

void Editor::autoWhiteBalance()
{
    if (!m_photo || isMeasuring())
        return;
    m_measuring = m_photo;
    core::autoWhiteBalance(m_workspace, *m_photo, core::Actor::User,
        [link = m_link, photo = *m_photo, done = report(couldNotFindWhite)](const auto & result) {
            if (link->editor && link->editor->m_measuring == photo)
                link->editor->m_measuring.reset();
            done(result);
        });
    m_on_change();
}

void Editor::turn(int quarters)
{
    if (!m_photo)
        return;
    m_workspace.submit({*m_photo}, [quarters](core::Command & command) {
        core::Document & document = command.document();
        const int turned = ((document.state()->framing.turn / 90 + quarters) % 4 + 4) % 4 * 90;
        const auto result = document.apply({{{model::ParamId::turn, std::to_string(turned)}}}, model::ParamId::turn,
            core::Actor::User);
        if (result)
            command.finish(core::CommandResult{*result == core::CommitResult::Added, document.revision()});
        else
            command.finish(std::unexpected(result.error()));
    }, report(couldNotChange));
}

bool Editor::isMeasuring() const
{
    return m_photo && m_measuring == m_photo;
}

void Editor::reset(model::ParamId id)
{
    cancelChange();
    if (isInTool(id))
    {
        for (const auto & [changed, value] : core::resetPatch({id}, *shownState(), document()->profiles()).values)
            setInChange(changed, value);
        return;
    }
    if (m_photo)
        core::reset(m_workspace, *m_photo, {id}, core::Actor::User, report(couldNotChange));
}

void Editor::reset(std::set<model::ParamId> ids)
{
    cancelChange();
    if (m_photo)
        core::reset(m_workspace, *m_photo, std::move(ids), core::Actor::User, report(couldNotChange));
}

void Editor::resetAll()
{
    std::set<model::ParamId> all;
    for (const core::ParamInfo & info : core::paramList())
        all.insert(info.id);
    reset(std::move(all));
}

void Editor::undo()
{
    if (m_change)
        cancelChange();
    else if (m_photo)
        core::undo(m_workspace, *m_photo, report(couldNotChange));
}

void Editor::redo()
{
    if (m_change)
        cancelChange();
    else if (m_photo)
        core::redo(m_workspace, *m_photo, report(couldNotChange));
}

void Editor::goTo(size_t position)
{
    if (m_change)
        cancelChange();
    else if (m_photo)
        core::goTo(m_workspace, *m_photo, position, report(couldNotChange));
}

const core::HistoryEntry * Editor::undoStep() const
{
    const core::Document * photo = document();
    if (!photo || !photo->checkEditable() || photo->history().position() == 0)
        return nullptr;
    return &photo->history().current();
}

const core::HistoryEntry * Editor::redoStep() const
{
    const core::Document * photo = document();
    if (!photo || !photo->checkEditable() || photo->history().position() + 1 >= photo->history().entries().size())
        return nullptr;
    return &photo->history().entries()[photo->history().position() + 1];
}

SaveState Editor::saveState() const
{
    const core::Document * photo = document();
    if (!photo)
        return SaveState::NoEdits;
    if (photo->isReadOnly())
        return SaveState::ViewOnly;
    if (m_save_failed == m_photo)
        return SaveState::Failed;
    if (std::ranges::contains(m_workspace.unsavedPhotos(), *m_photo))
        return SaveState::Waiting;
    return photo->history().entries().size() > 1 ? SaveState::Saved : SaveState::NoEdits;
}

const std::string & Editor::opening() const
{
    return m_opening;
}

Message Editor::notice() const
{
    return !m_notice && m_save_failed ? couldNotSave(*m_save_failed) : m_notice;
}

void Editor::showNotice(Message message)
{
    m_notice = std::move(message);
    m_on_change();
}

void Editor::dismissNotice()
{
    m_notice = nullptr;
    m_on_change();
}

void Editor::followFile(const core::Event & event)
{
    if (m_save_failed == event.photo)
        m_save_failed.reset();
    if (m_measuring == event.photo)
        m_measuring.reset();
    if (m_photo != event.photo)
        return m_on_change();
    m_change.reset();
    if (event.type == core::EventType::PhotoRemoved)
    {
        m_photo.reset();
        ++m_photo_number;
        return m_on_change();
    }
    m_photo = event.new_photo;
    m_is_following = true;
    core::load(m_workspace, *m_photo, [link = m_link, photo = event.new_photo](const auto & result) {
        if (!link->editor || link->editor->m_photo != photo)
            return;
        Editor & editor = *link->editor;
        editor.m_is_following = false;
        if (!result)
        {
            editor.m_photo.reset();
            ++editor.m_photo_number;
            editor.m_notice = couldNotOpen(fileName(photo), result.error());
        }
        editor.m_on_change();
    });
    m_on_change();
}

void Editor::handle(const core::Event & event)
{
    if (event.type == core::EventType::PhotoMoved || event.type == core::EventType::PhotoRemoved)
        return followFile(event);
    if (event.type == core::EventType::SaveFailed)
        m_save_failed = event.photo;
    else if (event.type == core::EventType::SaveRecovered && m_save_failed == event.photo)
        m_save_failed.reset();
    else if (event.photo == m_photo || event.photo == m_loading)
    {
        if (Message message = describe(event))
            m_notice = std::move(message);
    }
    m_on_change();
}

bool Editor::begin(model::ParamId id, bool by_key)
{
    if (isToolOpen())
    {
        if (!isInTool(id))
            return false;
        m_change->target = id;
        m_change->by_key = by_key;
        m_change->grab = 0.0f;
        return true;
    }
    m_change.reset();
    auto session = beginSession(id);
    if (session)
        m_change = Change{.session = std::move(session), .target = id, .by_key = by_key};
    return m_change.has_value();
}

std::shared_ptr<core::EditSession> Editor::beginSession(core::Action action)
{
    if (!m_photo)
        return nullptr;
    auto session = m_workspace.begin(*m_photo, action, core::Actor::User);
    if (session)
        return std::make_shared<core::EditSession>(std::move(*session));
    showNotice(couldNotChange(session.error()));
    return nullptr;
}

void Editor::setInChange(model::ParamId id, model::ParamValue value)
{
    if (const auto result = m_change->session->set(id, value); !result)
        showNotice(couldNotChange(result.error()));
    m_on_change();
}

void Editor::commitChange()
{
    if (m_change->tool)
    {
        m_change->target.reset();
        return;
    }
    const std::shared_ptr<core::EditSession> session = std::move(m_change->session);
    const std::optional<Item> item = m_change->item;
    m_change.reset();
    commit(session, report(couldNotChange), item);
}

bool Editor::beginItem(model::ParamId list, core::Operation operation, Item item, bool by_key)
{
    const std::shared_ptr<const model::EditState> shown = shownState();
    m_change.reset();
    auto session = beginSession(operation);
    if (!session)
        return false;
    m_change = Change{.session = std::move(session), .target = list, .by_key = by_key, .item = item};
    setInChange(list, *core::storedValue(*shown, list)); // also a change that is still ending
    return true;
}

bool Editor::beginSpot(size_t index, bool by_key)
{
    return beginItem(model::ParamId::spots, core::Operation::ChangeSpot, {core::commitSpot, index}, by_key);
}

bool Editor::beginGradient(size_t index, bool by_key)
{
    return beginItem(model::ParamId::local_adjustments, core::Operation::ChangeLocalAdjustment, {core::commitLocalAdjustment, index}, by_key);
}

void Editor::addGradient(uint64_t revision, model::LocalAdjustment gradient)
{
    if (m_photo)
        core::addLocalAdjustment(m_workspace, *m_photo, revision, std::move(gradient), core::Actor::User, report(couldNotChange));
}

void Editor::changeGradient(size_t index, core::LocalAdjustmentChange change)
{
    cancelChange();
    if (m_photo)
        core::changeLocalAdjustment(m_workspace, *m_photo, std::nullopt, index, std::move(change), core::Actor::User, report(couldNotChange));
}

void Editor::removeGradient(size_t index)
{
    if (m_photo)
        core::removeLocalAdjustment(m_workspace, *m_photo, std::nullopt, index, core::Actor::User, report(couldNotChange));
}

void Editor::addSpot(uint64_t revision, model::Point place, float radius)
{
    if (m_photo)
        core::addSpot(m_workspace, *m_photo, revision, place, radius, std::nullopt, core::Actor::User, report(couldNotChange));
}

void Editor::removeSpot(size_t index)
{
    if (m_photo)
        core::removeSpot(m_workspace, *m_photo, std::nullopt, index, core::Actor::User, report(couldNotChange));
}

void Editor::commit(std::shared_ptr<core::EditSession> session, core::CommandDone done, std::optional<Item> item)
{
    if (session->patch().values.empty())
        return session->cancel();
    m_committing = session;
    auto finish = [link = m_link, session, done = std::move(done)](const auto & result) {
        if (link->editor && link->editor->m_committing == session)
            link->editor->m_committing.reset();
        done(result);
    };
    if (item)
        item->commit(m_workspace, session, item->index, std::move(finish));
    else
        core::commit(m_workspace, session, std::move(finish));
}

core::CommandDone Editor::report(Message (*describe_error)(const model::Error &), bool for_every_photo)
{
    return [link = m_link, photo = m_photo, describe_error, for_every_photo](const auto & result) {
        if (!link->editor)
            return;
        if (!result && result.error().code != model::ErrorCode::Cancelled &&
            (for_every_photo || link->editor->m_photo == photo))
        {
            link->editor->showNotice(describe_error(result.error()));
        }
        else
            link->editor->m_on_change();
    };
}
}
