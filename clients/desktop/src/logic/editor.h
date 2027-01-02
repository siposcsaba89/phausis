#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include <core/local_adjustments.h>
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

struct LocalControl;

/// What a slider changes: a setting of the photo, or a number of one of its gradients.
struct SliderTarget
{
    SliderTarget(model::ParamId id) : id(id) {}
    SliderTarget(const LocalControl & control, size_t gradient) :
        id(model::ParamId::local_adjustments), local(&control), gradient(gradient) {}

    model::ParamId id;
    const LocalControl * local = nullptr;
    size_t gradient = 0;

    bool operator==(const SliderTarget &) const = default;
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
    void pressSlider(SliderTarget target, float pointer, float half_thumb);
    void moveSlider(float pointer);
    void releaseSlider();
    /// A held arrow key is one change, which ends with finishKeys().
    void stepByKey(SliderTarget target, int direction);
    void finishKeys();
    void cancelChange();
    bool isChanging() const;

    /// For other gestures than sliders: each begin() ends with commitChange() or cancelChange(). A change by key also
    /// ends with finishKeys(). False when the photo cannot be changed.
    bool begin(model::ParamId id, bool by_key);
    void setInChange(model::ParamId id, model::ParamValue value);
    void commitChange();
    /// As begin() for one of the spots. Its source is found again at the end when the user did not choose it.
    bool beginSpot(size_t index, bool by_key);
    /// The place is 0 to 1 of the picture with this revision, the radius a share of the width of the sensor.
    void addSpot(uint64_t revision, model::Point place, float radius);
    void removeSpot(size_t index);

    /// As begin() for one of the gradients.
    bool beginGradient(size_t index, bool by_key);
    /// The shape is on the picture with this revision.
    void addGradient(uint64_t revision, model::LocalAdjustment gradient);
    void changeGradient(size_t index, core::LocalAdjustmentChange change);
    void removeGradient(size_t index);

    /// A tool collects changes of its settings in one step of the history. Sliders, set() and reset() of these settings
    /// work inside it. Other photos and the end of the window commit it.
    bool beginTool(core::Operation operation, std::vector<model::ParamId> settings);
    bool isToolOpen() const;
    /// Only what was changed since the start of the tool.
    const model::EditPatch & toolPatch() const;
    void setToolPatch(const model::EditPatch & patch);
    void commitTool();
    void cancelTool();

    void set(model::ParamId id, model::ParamValue value);
    /// The point is 0 to 1 of the picture with this revision, the radius a share of the width of the sensor.
    void pickWhiteBalance(uint64_t revision, model::Point point, float radius);
    void autoWhiteBalance();
    /// By quarters, clockwise. Each call is one step also when the one before is still waiting.
    void turn(int quarters);
    /// The automatic white balance of this photo is being calculated.
    bool isMeasuring() const;
    void reset(model::ParamId id);
    /// In one step of the history. Not for the settings of an open tool.
    void reset(std::set<model::ParamId> ids);
    void resetAll();
    /// During a change they only cancel it. They do nothing while a tool is open.
    void undo();
    void redo();
    /// To any step of the history, as undo() and redo().
    void goTo(size_t position);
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
    struct Tool
    {
        core::Operation operation;
        std::vector<model::ParamId> settings;
    };
    /// Changes only one of a list in the photo.
    struct Item
    {
        void (*commit)(core::Workspace &, std::shared_ptr<core::EditSession>, size_t, core::CommandDone);
        size_t index;
    };
    struct Change
    {
        std::shared_ptr<core::EditSession> session;
        std::optional<SliderTarget> target; /// of the control that moves. A tool stays open without one
        bool by_key = false;
        float grab = 0.0f;
        std::optional<Tool> tool;
        std::optional<Item> item;
    };

    void load(uint64_t number, const model::PhotoId & photo);
    /// Each time the photo is opened.
    void tellNotApplied();
    /// Once for each camera, and not in place of another notice.
    void tellApproximateColours();
    void failOpen(const model::Error & error);
    void handle(const core::Event & event);
    /// The photo stays open in its new place, or closes when it is in the recycle bin.
    void followFile(const core::Event & event);
    std::shared_ptr<core::EditSession> beginSession(core::Action action);
    bool isInTool(model::ParamId id) const;
    void commit(std::shared_ptr<core::EditSession> session, core::CommandDone done, std::optional<Item> item = {});
    bool beginSlider(const SliderTarget & target, bool by_key);
    bool beginItem(model::ParamId list, core::Operation operation, Item item, bool by_key);
    /// Empty when the gradient or its number does not exist.
    std::optional<float> valueOf(const SliderTarget & target) const;
    void setInChange(const SliderTarget & target, float value);
    /// Reports errors only, and those of a photo that is not shown any more only when they must not be missed.
    core::CommandDone report(Message (*describe_error)(const model::Error &), bool for_every_photo = false);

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
    std::set<std::string> m_told_approximate; /// models of cameras
    std::optional<model::PhotoId> m_save_failed;
};
}
