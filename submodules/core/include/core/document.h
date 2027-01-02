#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <color/geometry.h>
#include <color/profile_store.h>
#include <model/edit.h>
#include <model/error.h>
#include <model/photo.h>
#include <model/render.h>
#include "core/edit_session.h"
#include "core/history.h"
#include "core/mark.h"
#include "core/photo_profiles.h"

namespace core
{
enum class DocumentChange
{
    Edit, /// another current state
    Image, /// the same state looks different, because the profiles have changed
    Mark
};

/// The edits of one loaded photo. It holds no pixels.
class Document
{
public:
    static model::Result<std::unique_ptr<Document>> create(model::PhotoId photo, model::PhotoInfo info,
        std::shared_ptr<const color::ProfileStore> store, std::optional<History> history = std::nullopt,
        uint64_t first_revision = 1, Mark mark = {});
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
    /// Also true when all changes were undone.
    bool hasEdit() const;
    /// It looks different from the unedited photo.
    bool isEdited() const;
    const Mark & mark() const;
    /// False when crop, angle or turn have changed since, so positions in the image of that revision are not valid now.
    bool isSameImage(uint64_t revision) const;
    /// False when a spot was added, changed or removed since, so their numbers are not valid now.
    bool hasSameSpots(uint64_t revision) const;
    /// The same for the gradients.
    bool hasSameLocalAdjustments(uint64_t revision) const;
    color::Geometry geometry() const;
    /// The part of the sensor that the photo shows without a crop.
    model::Size sensorSize() const;
    /// Of the finished image: upright, straightened and cropped.
    model::Size imageSize() const;
    /// The same for the preview of a session.
    model::Size imageSize(const model::EditState & state) const;
    size_t openSessions() const;
    /// The current state names a profile this photo cannot use now.
    bool isProfileMissing() const;

    /// Then nothing can change the edits.
    void setReadOnly(bool read_only);
    bool isReadOnly() const;
    /// A JPEG. It can have a mark but no edits.
    bool isOnlyShown() const;
    /// Fails for both.
    model::Result<void> checkEditable() const;
    void setListener(std::function<void(DocumentChange)> listener);

    [[nodiscard]] EditSession begin(Action action, Actor actor, GroupId group = GroupId::None);
    /// Applies the whole patch or nothing.
    model::Result<CommitResult> apply(const model::EditPatch & patch, Action action, Actor actor,
        GroupId group = GroupId::None);
    /// For values taken from a photo. They can be outside the ranges for clients.
    model::Result<CommitResult> applyMeasured(const model::EditPatch & patch, Action action, Actor actor,
        GroupId group = GroupId::None, std::optional<std::string> label = {});
    CommitResult addExternalChange(HistoryEntry entry);
    bool undo();
    bool redo();
    model::Result<void> goTo(size_t history_position);
    /// It is not in the history and keeps the revision.
    model::Result<CommitResult> setMark(const Mark & mark);

    /// An unedited photo gets the new default profile, an edited one keeps its history.
    void setProfileStore(std::shared_ptr<const color::ProfileStore> store);

    /// For the current state or the preview of a session. The client adds size, format and view.
    model::RenderRequest renderRequest(std::shared_ptr<const model::EditState> state) const;
    /// For an image to write as a JPEG, of the current state when there is no other. It is never larger than the pixels of the photo.
    model::RenderRequest imageRequest(const model::Rect & region, std::optional<int32_t> longest_side,
        model::Priority priority, std::shared_ptr<const model::EditState> other_state = nullptr) const;
private:
    friend class EditSession;

    Document(model::PhotoId photo, std::shared_ptr<const model::PhotoInfo> info,
        std::shared_ptr<const color::ProfileStore> store, std::optional<History> history, uint64_t first_revision,
        Mark mark);
    model::Result<CommitResult> add(HistoryEntry entry);
    void changed(DocumentChange change);

    model::PhotoId m_photo;
    std::shared_ptr<const model::PhotoInfo> m_info;
    std::shared_ptr<const PhotoProfiles> m_profiles;
    bool m_was_edited;
    History m_history;
    Mark m_mark;
    uint64_t m_revision;
    uint64_t m_geometry_revision; /// the first one with the current geometry
    color::Geometry m_geometry;
    uint64_t m_spots_revision; /// the first one with the current spots
    model::Spots m_spots;
    uint64_t m_local_adjustments_revision; /// the first one with the current gradients
    model::LocalAdjustments m_local_adjustments;
    size_t m_open_sessions = 0;
    bool m_read_only = false;
    std::function<void(DocumentChange)> m_listener;
};
}
