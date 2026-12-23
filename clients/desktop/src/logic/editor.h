#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <core/workspace.h>
#include "logic/texts.h"

namespace desktop
{
enum class SaveState
{
    NoEdits,
    Waiting,
    Saved,
    Failed,
    ViewOnly
};

/// The photo of the window and the change in progress. It holds no values of its own: they are in the core, or in an
/// edit session of the core while a control moves. Belongs to the main thread, and must end before the workspace.
class Editor
{
public:
    Editor(core::Workspace & workspace, std::shared_ptr<core::Workers> workers, std::function<void()> on_change);
    ~Editor();
    Editor(const Editor &) = delete;
    Editor & operator=(const Editor &) = delete;

    /// The photo shown so far stays until the new one is loaded, also when that fails. The last call wins.
    void open(const std::filesystem::path & file);
    /// For other threads: runs functions on the main thread, or not at all after the end of the editor.
    std::function<void(std::function<void(Editor &)>)> later();

    /// Null without a photo. Valid until the next Workspace::runPending().
    const core::Document * document() const;
    /// Grows with every photo.
    uint64_t photoNumber() const;
    /// The file has just been moved, and its edit is being read in the new place. There is no document until then.
    bool isFollowing() const;
    /// With the change in progress. Null without a photo.
    std::shared_ptr<const model::EditState> shownState() const;

    /// The pointer is 0 to 1 of the rail. Pressing the thumb does not move it, pressing the rail does.
    void pressSlider(model::ParamId id, float pointer, float half_thumb);
    void moveSlider(float pointer);
    void releaseSlider();
    /// A held arrow key is one change, which ends with finishKeys().
    void stepByKey(model::ParamId id, int direction);
    void finishKeys();
    void cancelChange();
    bool isChanging() const;

    /// For other gestures than sliders: each begin() ends with commitChange() or cancelChange(). A change by key also
    /// ends with finishKeys(). False when the photo cannot be changed.
    bool begin(model::ParamId id, bool by_key);
    void setInChange(model::ParamValue value);
    void commitChange();

    void set(model::ParamId id, model::ParamValue value);
    /// The point is 0 to 1 of the picture with this revision, the radius a share of the width of the sensor.
    void pickWhiteBalance(uint64_t revision, model::Point point, float radius);
    void autoWhiteBalance();
    /// The automatic white balance of this photo is being calculated.
    bool isMeasuring() const;
    void reset(model::ParamId id);
    void resetAll();
    /// During a change they only cancel it.
    void undo();
    void redo();
    /// What undo() and redo() would take back or repeat. Null when there is nothing.
    const core::HistoryEntry * undoStep() const;
    const core::HistoryEntry * redoStep() const;

    SaveState saveState() const;
    /// The name of the file that is being opened, or nothing.
    const std::string & opening() const;
    /// For the user, or nothing.
    Message notice() const;
    void showNotice(Message message);
    void dismissNotice();
private:
    struct Link;
    struct Change
    {
        model::ParamId id;
        std::shared_ptr<core::EditSession> session;
        bool by_key = false;
        float grab = 0.0f;
    };

    void load(uint64_t number, const model::PhotoId & photo);
    void failOpen(const model::Error & error);
    void handle(const core::Event & event);
    /// The photo stays open in its new place, or closes when it is in the recycle bin.
    void followFile(const core::Event & event);
    /// Reports errors only.
    core::CommandDone report(Message (*describe_error)(const model::Error &));

    core::Workspace & m_workspace;
    std::shared_ptr<core::Workers> m_workers;
    std::function<void()> m_on_change;
    std::shared_ptr<Link> m_link; /// for calls that can come after the end
    int m_subscription = 0;

    std::optional<model::PhotoId> m_photo;
    uint64_t m_photo_number = 0;
    uint64_t m_open_number = 0;
    std::optional<model::PhotoId> m_loading;
    bool m_is_following = false;
    std::string m_opening;

    std::optional<Change> m_change;
    std::shared_ptr<core::EditSession> m_committing;

    std::optional<model::PhotoId> m_measuring;

    Message m_notice;
    std::optional<model::PhotoId> m_save_failed;
};
}
