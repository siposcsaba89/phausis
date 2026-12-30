#pragma once

#include <any>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include <color/profile_store.h>
#include <model/analysis.h>
#include <model/edit.h>
#include <model/error.h>
#include <model/image_writer.h>
#include <model/look_fit.h>
#include <model/look_library.h>
#include <model/photo.h>
#include <model/render.h>
#include "core/document.h"
#include "core/edit_files.h"
#include "core/export_files.h"
#include "core/gallery_history.h"
#include "core/file_system.h"
#include "core/imported_store.h"
#include "core/jobs.h"
#include "core/moved_files.h"
#include "core/photo_catalogue.h"
#include "core/workers.h"

namespace core
{
class ImportPlaces;
class MainQueue;
class Workspace;

using Time = std::chrono::steady_clock::time_point;

class PresetFiles;

struct Services
{
    std::shared_ptr<model::PhotoSource> source;
    std::shared_ptr<model::Renderer> renderer;
    std::shared_ptr<EditFiles> files;
    std::shared_ptr<Workers> workers;
    std::shared_ptr<const color::ProfileStore> profiles;
    std::shared_ptr<model::ImageWriter> writer = {}; /// without it there is no export and no preview as a JPEG
    std::shared_ptr<ExportFiles> exports = {}; /// without it there is no export
    std::shared_ptr<model::Analysis> analysis = {}; /// optional
    std::shared_ptr<FileSystem> disk = {}; /// without it no files can be moved
    std::shared_ptr<GalleryHistory> gallery = std::make_shared<GalleryHistory>();
    std::shared_ptr<PresetFiles> presets = {}; /// without it there are none
    std::shared_ptr<model::LookLibrary> looks = {}; /// without it there are only the profiles above
    std::shared_ptr<model::LookFitter> look_fitter = {}; /// without it no look can be learned
    std::shared_ptr<ImportedStore> imported = {}; /// without it nothing can be imported
    std::shared_ptr<PhotoCatalogue> catalogue = {}; /// optional
    std::shared_ptr<Workers> background = {}; /// for long work nobody waits for. Without it the others do it, one after another
    std::shared_ptr<ImportPlaces> places = {}; /// without it no cameras and cards are found
    /// Runs work that can hang. Nobody waits for it.
    std::function<void(std::function<void()>)> start_thread = [](std::function<void()> work) { std::thread(std::move(work)).detach(); };
    /// After so long without a file or a block a camera or card is given up as Disconnected.
    std::chrono::milliseconds longest_silence{30000};
    std::function<Time()> now = std::chrono::steady_clock::now;
    /// Tells the main loop to call runPending(). It comes from any thread and must only give a signal.
    std::function<void()> wake = {};
};

struct WorkspaceSettings
{
    size_t max_documents = 200;
    std::chrono::milliseconds save_delay{500};
    std::chrono::milliseconds first_retry{2000}; /// doubled after every failed save
    std::chrono::milliseconds longest_retry{60000};
};

enum class EventType
{
    EditChanged,
    ImageChanged, /// the same edit looks different
    MarkChanged, /// the rating or the flag
    ProfilesChanged, /// the list of profiles
    ProfileMissing, /// the default profile is shown instead
    EditUnreadable,
    EditReadOnly, /// saved by a newer version
    ExternalChange, /// another program has changed the saved edit
    SaveFailed, /// reported once, tried again until it succeeds
    SaveRecovered,
    JobChanged, /// progress or the end of a job
    PhotoMoved, /// or renamed: the photo is gone, and new_photo has its edits. Not sent when it was only copied
    PhotoRemoved /// to the recycle bin
};

struct Event
{
    EventType type;
    model::PhotoId photo;
    std::string message = {};
    uint64_t job = 0;
    model::PhotoId new_photo = {};
};

struct CommandResult
{
    bool changed = false;
    uint64_t revision = 0; /// of the changed photo
    std::vector<model::ParamId> skipped = {}; /// settings that could not be copied

    bool operator==(const CommandResult &) const = default;
};

using CommandDone = std::function<void(model::Result<CommandResult>)>;

/// An action that has reached its turn. It keeps its place in the queues until finish() is called.
class Command
{
public:
    Document & document(size_t index = 0) const;
    /// Only the first call counts.
    void finish(model::Result<CommandResult> result);
    /// Returns a function for another thread. It leads to one call of next on the main thread, or to none when the
    /// command has ended before.
    template <typename T>
    std::function<void(T)> continueWith(std::function<void(Command &, T)> next)
    {
        return [resume = resumeWith([next = std::move(next)](Command & command, std::any value) {
            next(command, std::any_cast<T>(std::move(value)));
        })](T value) { resume(std::move(value)); };
    }
private:
    friend class Workspace;

    std::function<void(std::any)> resumeWith(std::function<void(Command &, std::any)> next);

    Workspace * m_workspace = nullptr;
    uint64_t m_number = 0;
    std::vector<model::PhotoId> m_photos;
    std::function<void(Command &)> m_action;
    std::function<void(Command &, std::any)> m_next;
    CommandDone m_done;
    bool m_running = false;
    bool m_needs_document = true; /// false: it also runs for a photo that cannot be read
    bool m_moves_files = false; /// a worker does it right now, so the command cannot end before
    bool m_runs_while_closing = false;
};

class KeptStates
{
public:
    /// Null until the photo is loaded.
    std::shared_ptr<const model::EditState> of(const model::PhotoId & photo) const;
private:
    friend class Workspace;

    void keep(const model::PhotoId & photo, const Document & document);

    std::set<model::PhotoId> m_wanted;
    std::map<model::PhotoId, std::shared_ptr<const model::EditState>> m_states;
};

/// Owns the documents of all photos. Everything except post() belongs to the main thread. Completion functions and
/// events come only from runPending() and the destructor.
class Workspace
{
public:
    explicit Workspace(Services services, WorkspaceSettings settings = {});
    /// Completes waiting commands with an error. Unsaved changes are lost, so call close() before. Sessions must end
    /// before.
    ~Workspace();
    Workspace(const Workspace &) = delete;
    Workspace & operator=(const Workspace &) = delete;

    /// The action runs when it is first in the queues of all photos and all are loaded.
    void submit(std::vector<model::PhotoId> photos, std::function<void(Command &)> action, CommandDone done);
    /// Moves the files of a photo on a worker, after the commands before and with everything saved. When the work
    /// succeeds the photo is gone, and its document and the later commands for it with it. Otherwise nothing may have
    /// changed. Without a new photo it was removed. When the files were only copied, the old photo stays as it is. The photo is not loaded for it, so this works for damaged ones too.
    /// A step of something that must not stay half done also runs after close().
    void submitMove(model::PhotoId photo, std::optional<model::PhotoId> new_photo,
        std::function<model::Result<MovedFiles>()> work, std::function<void(model::Result<MovedFiles>)> done,
        bool runs_while_closing = false);
    void post(std::function<void()> function);
    /// Returns a function for another thread. It passes its value to next on the main thread, or drops it when the
    /// workspace does not exist any more.
    template <typename T>
    std::function<void(T)> onMainThread(std::function<void(T)> next)
    {
        return [post = poster(), next = std::move(next)](T value) {
            post([next, value = std::make_shared<T>(std::move(value))] { next(std::move(*value)); });
        };
    }
    void runPending();
    /// When runPending() must be called without another reason.
    std::optional<Time> nextDeadline() const;

    /// The edits that these photos have now, after the commands that wait for them, whatever changes them later. A photo that is not
    /// loaded is not loaded for it.
    std::shared_ptr<const KeptStates> keepStates(const std::vector<model::PhotoId> & photos);
    /// Null when the photo is not loaded. Valid until the next runPending().
    const Document * find(const model::PhotoId & photo);
    /// Needs a loaded photo.
    model::Result<EditSession> begin(const model::PhotoId & photo, Action action, Actor actor,
        GroupId group = GroupId::None);
    /// Tells what was just read from the disk, because another program can change its stars at any time. It changes only a
    /// loaded photo without a saved edit or mark.
    void noteForeignMark(const ListedPhoto & listed);
    void setProfileStore(std::shared_ptr<const color::ProfileStore> store);
    model::Renderer & renderer() const;
    const Services & services() const;
    Jobs & jobs();

    int subscribe(std::function<void(const Event &)> listener);
    void unsubscribe(int subscription);

    std::vector<model::PhotoId> unsavedPhotos() const;
    /// Saves at once and waits until it is done or has failed. For systems that can end the program without a word.
    void saveNow();
    /// Cancels jobs and what waits for a file or the renderer, runs the other commands and saves. A file that is being
    /// written is finished. Later commands are cancelled.
    /// After a failed save it can be called again.
    void close();
    bool isClosed() const;
    void waitUntilClosed();
private:
    friend class Command;

    struct LoadedPhoto
    {
        model::PhotoInfo info;
        LoadedEdit edit;
    };

    struct Photo
    {
        std::deque<std::shared_ptr<Command>> queue;
        std::unique_ptr<Document> document;
        uint64_t load_number = 0;
        uint64_t last_used = 0;
        bool profile_missing = false;

        std::string unknown_fields;
        std::optional<PhotoFingerprint> fingerprint;
        std::optional<uint64_t> saved_content;
        uint64_t saved_revision = 0;
        Mark saved_mark;
        bool saving = false;
        std::optional<Time> save_at;
        std::optional<std::chrono::milliseconds> retry;
        std::function<void(model::Result<void>)> after_save; /// when everything is saved or a save has failed
        bool is_moving = false; /// then it accepts no edit session and is not saved
    };

    struct Move
    {
        std::optional<model::PhotoId> new_photo;
        std::function<model::Result<MovedFiles>()> work;
        MovedFiles result = {};
    };

    std::function<void(std::function<void()>)> poster() const;

    void submit(std::shared_ptr<Command> command);
    /// Gives the first command in the queue its turn, or loads the photo for it. Forgets a photo that nobody needs.
    void advance(const model::PhotoId & id);
    void startLoad(const model::PhotoId & id, Photo & photo);
    void loaded(const model::PhotoId & id, uint64_t load_number, model::Result<LoadedPhoto> result);
    void failLoad(const model::PhotoId & id, const model::Error & error);

    void tryRun(const std::shared_ptr<Command> & command);
    void resume(uint64_t number, std::any value);
    void complete(const std::shared_ptr<Command> & command, model::Result<CommandResult> result);
    void cancelStuckCommands();
    void startMove(Command & command, const std::shared_ptr<Move> & move);
    void moveFiles(Command & command, const std::shared_ptr<Move> & move);
    void filesMoved(Command & command, Move & move, model::Result<MovedFiles> result);

    void changed(const model::PhotoId & id, Photo & photo, DocumentChange change);
    void checkProfile(const model::PhotoId & id, Photo & photo);
    void report(EventType type, const model::PhotoId & photo, std::string message = {});
    void deliverEvents();

    static bool hasOwnMark(const Photo & photo);
    static bool isUnsaved(const Photo & photo);
    void startDueSaves();
    void startSave(const model::PhotoId & id, Photo & photo);
    void saved(const model::PhotoId & id, uint64_t revision, Mark mark, Mark saved_mark, model::Result<SaveResult> result);
    void continueAfterSave(const model::PhotoId & id, Photo & photo, model::Result<void> result);
    static bool isInUse(const Photo & photo);
    void releaseDocuments();
    void release(std::map<model::PhotoId, Photo>::iterator photo);

    Services m_services;
    WorkspaceSettings m_settings;
    std::shared_ptr<MainQueue> m_queue;
    std::map<model::PhotoId, Photo> m_photos;
    std::map<uint64_t, std::shared_ptr<Command>> m_commands;
    std::deque<std::shared_ptr<Command>> m_ready;
    std::map<int, std::function<void(const Event &)>> m_listeners;
    std::vector<Event> m_events;
    std::vector<std::weak_ptr<KeptStates>> m_kept_states;
    Jobs m_jobs;
    uint64_t m_next_number = 1;
    uint64_t m_next_revision;
    bool m_running = false;
    bool m_closing = false;
};
}
