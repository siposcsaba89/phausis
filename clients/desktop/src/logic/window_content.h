#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "logic/controls.h"
#include "logic/editor.h"
#include "logic/gallery.h"
#include "logic/view.h"

namespace desktop
{
/// What the buttons of the window do. The style files use the names.
enum class UiAction
{
    OpenFolder,
    OpenPhoto,
    ShowGallery,
    ShowEditor,
    Previous,
    Next,
    SortByTime,
    SortByName,
    ToggleFolders,
    ToggleSubfolders,
    ClearSearch,
    Undo,
    Redo,
    ResetAll,
    DismissNotice,
    ZoomFit,
    ZoomFull,
    Minimise,
    Maximise,
    Close
};

std::optional<UiAction> findAction(std::string_view name);

/// Everything the window shows except the picture.
struct WindowContent
{
    bool has_photo = false;
    std::string photo_name;
    std::string photo_details;
    std::string opening;
    std::string save_text;
    bool save_problem = false;
    std::string undo_label; /// empty when there is nothing to undo
    std::string redo_label;
    bool can_change = false;
    std::vector<ControlSection> sections;
    std::string notice;
    std::string zoom_text;
    bool zoom_fit = true;
    bool zoom_full = false;
    std::string badge;

    bool in_gallery = false;
    std::string folder_name; /// empty before the first folder
    std::string photo_count;
    std::string empty_gallery; /// why there are no photos: "folder", "photos", "found" or nothing
    std::string search_text;
    bool by_time = true;
    bool descending = true;
    bool folders_shown = true;
    bool with_subfolders = true;
    std::string position; /// of the photo in the gallery, "3 / 120"
    bool has_previous = false;
    bool has_next = false;

    bool own_title_bar = false;
    bool maximised = false;
    bool active = true; /// has the keyboard
    bool maximise_hovered = false;
    bool maximise_pressed = false;

    bool operator==(const WindowContent &) const = default;
};

/// Fills in what comes from the photo, the view and the gallery.
WindowContent describeWindow(const Editor & editor, const View & view, const Gallery & gallery);
/// Of the upright photo.
model::Size photoSize(const core::Document & document);
}
