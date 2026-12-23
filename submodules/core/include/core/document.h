#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <color/profile_store.h>
#include <model/edit.h>
#include <model/error.h>
#include <model/photo.h>
#include <model/render.h>
#include "core/edit_session.h"
#include "core/history.h"
#include "core/photo_profiles.h"

namespace core
{
/// The edits of one loaded photo. It holds no pixels.
class Document
{
public:
    static model::Result<std::unique_ptr<Document>> create(model::PhotoId photo, model::PhotoInfo info,
        std::shared_ptr<const color::ProfileStore> store);
    ~Document();
    Document(const Document &) = delete;
    Document & operator=(const Document &) = delete;

    const model::PhotoId & photo() const;
    const model::PhotoInfo & info() const;
    const PhotoProfiles & profiles() const;
    const History & history() const;
    const std::shared_ptr<const model::EditState> & state() const;
    /// Grows with every change of the current state, also with undo and redo.
    uint64_t revision() const;
    size_t openSessions() const;

    [[nodiscard]] EditSession begin(std::string label, Actor actor, GroupId group = GroupId::None);
    /// Applies the whole patch or nothing.
    model::Result<CommitResult> apply(const model::EditPatch & patch, std::string label, Actor actor,
        GroupId group = GroupId::None);
    bool undo();
    bool redo();
    model::Result<void> goTo(size_t history_position);

    /// An unedited photo gets the new default profile, an edited one keeps its history.
    void setProfileStore(std::shared_ptr<const color::ProfileStore> store);

    /// For the current state or the preview of a session. The client adds size, format and view.
    model::RenderRequest renderRequest(std::shared_ptr<const model::EditState> state) const;
private:
    friend class EditSession;

    Document(model::PhotoId photo, std::shared_ptr<const model::PhotoInfo> info,
        std::shared_ptr<const color::ProfileStore> store);
    CommitResult add(HistoryEntry entry);

    model::PhotoId m_photo;
    std::shared_ptr<const model::PhotoInfo> m_info;
    std::shared_ptr<const PhotoProfiles> m_profiles;
    History m_history;
    uint64_t m_revision = 1;
    size_t m_open_sessions = 0;
};
}
