#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string_view>
#include <vector>
#include <RmlUi/Core/Element.h>
#include <SDL3/SDL_events.h>
#include <common/settings_store.h>
#include <core/photo_changes.h>
#include <core/workspace.h>
#include "logic/dialog_content.h"
#include "logic/key_table.h"
#include "logic/texts.h"
#include "logic/window_content.h"

namespace desktop
{
class ChangeSteps;
class Dialogs;
class Explorer;
class JobProgress;
class Ui;

/// What the parts of the window use together.
using ChooseFolder = std::function<void(const std::filesystem::path & start, std::function<void(std::filesystem::path)>)>;

struct Shared
{
    using Photos = std::vector<model::PhotoId>;

    /// The selected photos of the gallery, or the one that fills the window. Of a closed group only the one on top: for marks, names and
    /// the places of files.
    Photos chosenPhotos() const;
    /// The same with all photos of closed groups: for settings and the export. The large view has only the shown photo here too.
    Photos chosenWithGroups() const;
    /// The current one of them, or nothing.
    Photos currentPhoto() const;
    /// For a menu. Empty when it has none.
    std::string keyOf(Action action) const;
    void showInExplorer(const std::filesystem::path & path, bool is_folder) const;

    core::Workspace & workspace;
    common::SettingsStore & settings;
    const Texts & texts;
    const Actions & actions;
    const KeyTable & keys;
    Ui & ui;
    Dialogs & dialogs;
    JobProgress & progress;
    ChangeSteps & steps;
    Editor & editor;
    Gallery & gallery;
    Explorer & explorer;
    std::function<void()> redraw;
    std::function<void(Message)> tell;
    std::function<bool()> is_in_gallery;
    std::function<bool()> is_large; /// a view fills the window over the gallery, so everything is for the current photo only
    std::function<bool()> is_for_touch; /// the layout
    std::function<void(const core::MarkPatch &)> on_mark; /// the chosen photos are getting it
    /// Keeps what is not finished, also an open crop. False while the pointer still changes something.
    std::function<bool()> finish_edits;
    /// Asks with the dialog of the system. The function is called later, or never when the user chooses nothing.
    ChooseFolder choose_folder;
    /// For photos to import, which can also lie on a camera. The answer is only for core::chosenPlace().
    ChooseFolder choose_source;
    /// The same for a file. The types are their name and their endings, such as "jpg;jpeg".
    std::function<void(std::string types, std::string endings, std::function<void(std::filesystem::path)>)> choose_file;
    /// Before the next frame, for texts that are in the RML file.
    std::function<void()> reload_window;
};

/// A feature of the window. Application::startParts() makes it, and the rest it registers itself. Belongs to the main thread.
/// It ends before all it was given.
class Part
{
public:
    Part() = default;
    virtual ~Part() = default;
    Part(const Part &) = delete;
    Part & operator=(const Part &) = delete;

    virtual void addActions(Actions &) {}
    virtual void describe(WindowContent &) const {}
    /// Opens the drop-down list of a button. False when it belongs to another part.
    virtual bool openList(std::string_view, Rml::Element &) { return false; }
    /// Adds to the end of the drop-down list of a setting.
    virtual void extendList(model::ParamId, std::vector<MenuItem> &) {}
    /// For the first page of the settings window. They change something at once.
    virtual std::vector<DialogField> settings(const Texts &) { return {}; }
    virtual void handle(const SDL_Event &) {}
    virtual void update() {}
    /// When update() must be called without another reason.
    virtual std::optional<core::Time> nextDeadline() const { return std::nullopt; }
};
}
