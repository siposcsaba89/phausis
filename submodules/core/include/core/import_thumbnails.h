#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <vector>
#include <model/error.h>
#include <model/photo.h>
#include "core/import_source.h"
#include "core/workspace.h"

namespace core
{
/// The small pictures of the photos on a source, one after another on a thread of its own, because a camera can send only one
/// thing at a time. While it has something to read, nobody else may call the source. Belongs to the main thread, and nobody
/// waits for a source that hangs, also not at the end.
class ImportThumbnails
{
public:
    struct Wanted
    {
        size_t photo = 0;
        std::vector<SourceFile> files; /// the first one that has a thumbnail is taken
    };
    /// Called on the other thread.
    using OnThumbnail = std::function<void(size_t photo, model::Result<model::StoredThumbnail>)>;

    ImportThumbnails(Workspace & workspace, std::shared_ptr<ImportSource> source, OnThumbnail on_thumbnail);
    ~ImportThumbnails();
    ImportThumbnails(const ImportThumbnails &) = delete;
    ImportThumbnails & operator=(const ImportThumbnails &) = delete;

    /// The most important first. They replace all that have not started.
    void want(std::vector<Wanted> photos);
    /// Until then a thumbnail that was read is not read again.
    void taken(size_t photo);
    /// Reads nothing any more. The function is called on the main thread when the source is free, perhaps at once, or with
    /// false when the source does not answer. Nothing is called after the end of this object.
    void finish(std::function<void(bool is_free)> done);
private:
    struct State;

    Workspace & m_workspace;
    std::shared_ptr<State> m_state;
};
}
