#include "core/document.h"

#include <algorithm>
#include <cassert>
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
}

model::Result<std::unique_ptr<Document>> Document::create(model::PhotoId photo, model::PhotoInfo info,
    std::shared_ptr<const color::ProfileStore> store)
{
    if (info.own_profiles.empty() || !std::ranges::all_of(info.own_profiles, isUsable))
        return std::unexpected(model::Error{model::ErrorCode::Unsupported, "the photo has no complete colour profile"});
    return std::unique_ptr<Document>(new Document(
        std::move(photo), std::make_shared<const model::PhotoInfo>(std::move(info)), std::move(store)));
}

Document::Document(model::PhotoId photo, std::shared_ptr<const model::PhotoInfo> info,
    std::shared_ptr<const color::ProfileStore> store) :
    m_photo(std::move(photo)),
    m_info(std::move(info)),
    m_profiles(std::make_shared<const PhotoProfiles>(m_info, std::move(store))),
    m_history(uneditedState(*m_profiles))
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

size_t Document::openSessions() const
{
    return m_open_sessions;
}

EditSession Document::begin(std::string label, Actor actor, GroupId group)
{
    return EditSession(*this, std::move(label), actor, group);
}

model::Result<CommitResult> Document::apply(const model::EditPatch & patch, std::string label, Actor actor,
    GroupId group)
{
    const auto checked = checkPatch(patch, *m_profiles);
    if (!checked)
        return std::unexpected(checked.error());
    return add({std::make_shared<const model::EditState>(applyPatch(*state(), *checked, *m_profiles)),
                std::move(label), actor, group});
}

bool Document::undo()
{
    const bool moved = m_history.undo();
    m_revision += moved;
    return moved;
}

bool Document::redo()
{
    const bool moved = m_history.redo();
    m_revision += moved;
    return moved;
}

model::Result<void> Document::goTo(size_t history_position)
{
    const size_t before = m_history.position();
    const auto result = m_history.goTo(history_position);
    m_revision += m_history.position() != before;
    return result;
}

void Document::setProfileStore(std::shared_ptr<const color::ProfileStore> store)
{
    m_profiles = std::make_shared<const PhotoProfiles>(m_info, std::move(store));
    auto unedited = uneditedState(*m_profiles);
    if (*unedited != *m_history.entries().front().state && m_history.replaceOriginal(std::move(unedited)))
        ++m_revision;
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

CommitResult Document::add(HistoryEntry entry)
{
    if (!m_history.add(std::move(entry)))
        return CommitResult::NothingChanged;
    ++m_revision;
    return CommitResult::Added;
}
}
