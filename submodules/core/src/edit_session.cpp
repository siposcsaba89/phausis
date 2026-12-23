#include "core/edit_session.h"

#include <utility>
#include "core/document.h"
#include "core/edit_rules.h"

namespace core
{
namespace
{
std::unexpected<model::Error> ended()
{
    return std::unexpected(model::Error{model::ErrorCode::Cancelled, "the edit session has ended"});
}
}

void EditSession::Close::operator()(Document * document) const
{
    --document->m_open_sessions;
}

EditSession::EditSession(Document & document, std::string label, Actor actor, GroupId group) :
    m_document(&document), m_label(std::move(label)), m_actor(actor), m_group(group)
{
    ++document.m_open_sessions;
}

model::Result<void> EditSession::set(model::ParamId id, const model::ParamValue & value)
{
    if (!isOpen())
        return ended();
    auto checked = checkValue(id, value, m_document->profiles());
    if (!checked)
        return std::unexpected(checked.error());
    setValue(m_patch, id, std::move(*checked));
    m_preview_base.reset();
    return {};
}

model::Result<CommitResult> EditSession::commit()
{
    if (!isOpen())
        return ended();
    const auto result = m_document->add({preview(), std::move(m_label), m_actor, m_group});
    cancel();
    return result;
}

void EditSession::cancel()
{
    m_document.reset();
    m_patch.values.clear();
    m_preview.reset();
    m_preview_base.reset();
    m_preview_profiles.reset();
}

bool EditSession::isOpen() const
{
    return m_document != nullptr;
}

const model::PhotoId & EditSession::photo() const
{
    return m_document->photo();
}

const model::EditPatch & EditSession::patch() const
{
    return m_patch;
}

std::shared_ptr<const model::EditState> EditSession::preview()
{
    if (!isOpen())
        return nullptr;
    if (m_preview_base != m_document->state() || m_preview_profiles != m_document->m_profiles)
    {
        m_preview_base = m_document->state();
        m_preview_profiles = m_document->m_profiles;
        model::EditState state = applyPatch(*m_preview_base, m_patch, *m_preview_profiles);
        if (state == *m_preview_base)
            m_preview = m_preview_base;
        else if (!m_preview || state != *m_preview)
            m_preview = std::make_shared<const model::EditState>(std::move(state));
    }
    return m_preview;
}
}
