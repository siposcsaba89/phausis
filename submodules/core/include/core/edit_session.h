#pragma once

#include <memory>
#include <string>
#include <model/edit.h>
#include <model/error.h>
#include <model/photo.h>
#include "core/history.h"
#include "core/photo_profiles.h"

namespace core
{
class Document;

enum class CommitResult
{
    Added,
    NothingChanged
};

/// A patch being built. It is cancelled when it is destroyed without a commit. The document must live longer.
class EditSession
{
public:
    /// After an error the session keeps its earlier values.
    model::Result<void> set(model::ParamId id, const model::ParamValue & value);
    model::Result<CommitResult> commit();
    void cancel();

    bool isOpen() const;
    /// The session must be open.
    const model::PhotoId & photo() const;
    /// Only the values that were set.
    const model::EditPatch & patch() const;
    /// The current state plus the patch, null after the end. The same object until one of them changes.
    std::shared_ptr<const model::EditState> preview();
private:
    friend class Document;

    struct Close
    {
        void operator()(Document * document) const;
    };

    EditSession(Document & document, std::string label, Actor actor, GroupId group);

    std::unique_ptr<Document, Close> m_document;
    std::string m_label;
    Actor m_actor;
    GroupId m_group;
    model::EditPatch m_patch;

    std::shared_ptr<const model::EditState> m_preview;
    std::shared_ptr<const model::EditState> m_preview_base;
    std::shared_ptr<const PhotoProfiles> m_preview_profiles;
};
}
