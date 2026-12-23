#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "logic/controls.h"
#include "logic/editor.h"
#include "logic/view.h"

namespace desktop
{
/// What the buttons of the window do. The style files use the names.
enum class UiAction
{
    Open,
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

    bool own_title_bar = false;
    bool maximised = false;
    bool active = true; /// has the keyboard
    bool maximise_hovered = false;
    bool maximise_pressed = false;

    bool operator==(const WindowContent &) const = default;
};

/// Fills in what comes from the photo and the view.
WindowContent describeWindow(const Editor & editor, const View & view);
/// Of the upright photo.
model::Size photoSize(const core::Document & document);
}
