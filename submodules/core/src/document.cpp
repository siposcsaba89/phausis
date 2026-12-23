#include "core/document.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <utility>
#include "core/edit_rules.h"

namespace core
{
namespace
{
std::shared_ptr<const model::EditState> uneditedState(const PhotoProfiles & profiles)
{
    model::EditState state;
    state.profile = profiles.defaultId();
    return std::make_shared<const model::EditState>(std::move(state));
}

std::unexpected<model::Error> readOnly()
{
    return std::unexpected(model::Error{model::ErrorCode::ReadOnly,
        "the edits of this photo were saved by a newer version and cannot be changed"});
}
}

model::Result<std::unique_ptr<Document>> Document::create(model::PhotoId photo, model::PhotoInfo info,
    std::shared_ptr<const color::ProfileStore> store, std::optional<History> history, uint64_t first_revision)
{
    if (info.own_profiles.empty() || !std::ranges::all_of(info.own_profiles, isUsable))
        return std::unexpected(model::Error{model::ErrorCode::Unsupported, "the photo has no complete colour profile"});
    return std::unique_ptr<Document>(new Document(
        std::move(photo), std::make_shared<const model::PhotoInfo>(std::move(info)), std::move(store),
        std::move(history), first_revision));
}

Document::Document(model::PhotoId photo, std::shared_ptr<const model::PhotoInfo> info,
    std::shared_ptr<const color::ProfileStore> store, std::optional<History> history, uint64_t first_revision) :
    m_photo(std::move(photo)),
    m_info(std::move(info)),
    m_profiles(std::make_shared<const PhotoProfiles>(m_info, std::move(store))),
    m_history(history ? std::move(*history) : History(uneditedState(*m_profiles))),
    m_first_revision(first_revision),
    m_revision(first_revision)
{
}

Document::~Document()
{
    assert(m_open_sessions == 0);
}

const model::PhotoId & Document::photo() const
{
    return m_photo;
}

const model::PhotoInfo & Document::info() const
{
    return *m_info;
}

const PhotoProfiles & Document::profiles() const
{
    return *m_profiles;
}

const History & Document::history() const
{
    return m_history;
}

const std::shared_ptr<const model::EditState> & Document::state() const
{
    return m_history.current().state;
}

uint64_t Document::revision() const
{
    return m_revision;
}

bool Document::isSameImage(uint64_t revision) const
{
    return revision >= m_first_revision && revision <= m_revision;
}

color::Geometry Document::geometry() const
{
    return {m_info->orientation};
}

model::Size Document::imageSize() const
{
    const model::Size sensor = renderedSize();
    const Eigen::Vector2i size = geometry().imageSize({sensor.width, sensor.height});
    return {size.x(), size.y()};
}

model::Size Document::renderedSize() const
{
    const color::Rect2i & area = m_info->sensor.linearization.active_area;
    return {area.w, area.h};
}

size_t Document::openSessions() const
{
    return m_open_sessions;
}

bool Document::isProfileMissing() const
{
    return !m_profiles->find(state()->profile);
}

void Document::setReadOnly(bool read_only)
{
    m_read_only = read_only;
}

bool Document::isReadOnly() const
{
    return m_read_only;
}

void Document::setListener(std::function<void(DocumentChange)> listener)
{
    m_listener = std::move(listener);
}

EditSession Document::begin(std::string label, Actor actor, GroupId group)
{
    return EditSession(*this, std::move(label), actor, group);
}

model::Result<CommitResult> Document::apply(const model::EditPatch & patch, std::string label, Actor actor,
    GroupId group)
{
    const auto checked = checkPatch(patch, *m_profiles, state().get());
    if (!checked)
        return std::unexpected(checked.error());
    return applyMeasured(*checked, std::move(label), actor, group);
}

model::Result<CommitResult> Document::applyMeasured(const model::EditPatch & patch, std::string label, Actor actor,
    GroupId group)
{
    return add({std::make_shared<const model::EditState>(applyPatch(*state(), patch, *m_profiles)),
                std::move(label), actor, group});
}

CommitResult Document::addExternalChange(HistoryEntry entry)
{
    if (!m_history.add(std::move(entry)))
        return CommitResult::NothingChanged;
    changed(DocumentChange::Edit);
    return CommitResult::Added;
}

bool Document::undo()
{
    const bool moved = !m_read_only && m_history.undo();
    if (moved)
        changed(DocumentChange::Edit);
    return moved;
}

bool Document::redo()
{
    const bool moved = !m_read_only && m_history.redo();
    if (moved)
        changed(DocumentChange::Edit);
    return moved;
}

model::Result<void> Document::goTo(size_t history_position)
{
    if (m_read_only)
        return readOnly();
    const size_t before = m_history.position();
    const auto result = m_history.goTo(history_position);
    if (m_history.position() != before)
        changed(DocumentChange::Edit);
    return result;
}

void Document::setProfileStore(std::shared_ptr<const color::ProfileStore> store)
{
    const PhotoProfiles::Profile before = m_profiles->findOrDefault(state()->profile);
    m_profiles = std::make_shared<const PhotoProfiles>(m_info, std::move(store));
    auto unedited = uneditedState(*m_profiles);
    if (*unedited != *m_history.entries().front().state && m_history.replaceOriginal(std::move(unedited)))
        return changed(DocumentChange::Edit);
    const PhotoProfiles::Profile now = m_profiles->findOrDefault(state()->profile);
    if (m_open_sessions > 0 || color::contentId(*now) != color::contentId(*before))
        changed(DocumentChange::Image);
}

model::RenderRequest Document::renderRequest(std::shared_ptr<const model::EditState> state) const
{
    model::RenderRequest request;
    request.photo = m_photo;
    request.profile = m_profiles->findOrDefault(state->profile);
    request.white_balance = m_profiles->whiteBalance(*state);
    request.state = std::move(state);
    return request;
}

model::RenderRequest Document::imageRequest(const model::Rect & region, std::optional<int32_t> longest_side,
    model::Priority priority) const
{
    const double width = double(renderedSize().width) * region.width;
    const double height = double(renderedSize().height) * region.height;
    const double scale = longest_side ? std::min(1.0, *longest_side / std::max({width, height, 1.0})) : 1.0;
    const auto pixels = [scale](double side) { return std::max(int32_t(std::lround(side * scale)), 1); };
    model::RenderRequest request = renderRequest(state());
    request.region = region;
    request.output_size = {pixels(width), pixels(height)};
    request.format = model::OutputFormat::Rgb8;
    request.priority = priority;
    return request;
}

model::Result<CommitResult> Document::add(HistoryEntry entry)
{
    if (m_read_only)
        return readOnly();
    entry.unknown_state_fields = m_history.current().unknown_state_fields;
    return addExternalChange(std::move(entry));
}

void Document::changed(DocumentChange change)
{
    if (change == DocumentChange::Edit)
        ++m_revision;
    if (m_listener)
        m_listener(change);
}
}
