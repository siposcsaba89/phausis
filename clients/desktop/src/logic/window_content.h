#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "logic/controls.h"
#include "logic/crop_tool.h"
#include "logic/curve_tool.h"
#include "logic/editor.h"
#include "logic/gallery.h"
#include "logic/spot_tool.h"
#include "logic/view.h"

namespace desktop
{
/// What a press in the photo does.
enum class Tool
{
    None, /// moves the photo
    Picker, /// sets the white balance
    Crop,
    Spots
};

/// What the buttons of the window do. The style files use the names.
enum class UiAction
{
    OpenFolder,
    OpenPhoto,
    ShowGallery,
    ShowEditor,
    Previous,
    Next,
    TogglePick,
    ToggleReject,
    ReverseOrder,
    MeasureSharpness,
    StopMeasuring,
    ShowFolder,
    ShowAll,
    FilterPicked,
    FilterUnflagged,
    FilterRejected,
    ClearFilter,
    ToggleFolders,
    ToggleSubfolders,
    ToggleInfo,
    ClearSearch,
    CopySettings,
    PasteSettings,
    ClearSelection,
    Undo,
    Redo,
    ResetAll,
    DismissNotice,
    ZoomFit,
    ZoomFull,
    MarkClipping,
    ShowBefore,
    Compare,
    Adjust,
    Crop,
    TurnLeft,
    TurnRight,
    SwapCropSides,
    ResetCrop,
    CancelCrop,
    FinishCrop,
    Spots,
    ToggleCircles,
    RemoveSpot,
    PickWhiteBalance,
    AutoWhiteBalance,
    Export,
    Import,
    Minimise,
    Maximise,
    Close
};

std::optional<UiAction> findAction(std::string_view name);
std::optional<CropRatio> findCropRatio(std::string_view name);

struct CurveHandle
{
    float left = 0.0f; /// percent of the drawing
    float top = 0.0f;
    bool selected = false;

    bool operator==(const CurveHandle &) const = default;
};

struct InfoRow
{
    std::string label;
    std::string value;

    bool operator==(const InfoRow &) const = default;
};

/// Everything the window shows except the picture.
struct WindowContent
{
    bool has_photo = false;
    std::string photo_name;
    std::string photo_details;
    std::string opening; /// empty when no photo is being opened
    std::string save_text;
    bool save_problem = false;
    std::string undo_label; /// empty when there is nothing to undo
    std::string redo_label;
    std::string undo_hint;
    std::string redo_hint;
    bool can_change = false;
    bool can_mark = false;
    bool is_jpeg = false; /// the open photo, which can only be viewed
    std::vector<ControlSection> sections; /// without the curve, which has a place of its own
    ControlSection curve_section; /// without its control
    Control curve;
    std::vector<CurveHandle> curve_handles;
    std::string curve_background;
    bool curve_shows_after = false;
    std::string curve_input; /// of the selected point, or empty
    std::string curve_output;
    std::string help; /// the topic of the open explanation, or empty
    std::string shadows_text; /// share of clipped pixels, empty when it is not known
    std::string highlights_text;
    bool clips_shadows = false;
    bool clips_highlights = false;
    bool marks_clipping = false;
    bool shows_before = false; /// the photo without its edits
    bool compares = false; /// both sides, with a line between them
    bool can_show_before = false;
    Tool tool = Tool::None;
    std::vector<ControlChoice> crop_ratios;
    bool can_swap_crop = false;
    bool can_reset_crop = false;
    std::string spot_count;
    bool shows_circles = false;
    bool can_remove_spot = false;
    Control angle;
    bool measuring = false;
    std::string notice;
    std::string zoom_text;
    int rating = 0; /// of the open photo, or of the current one in the gallery
    bool is_picked = false;
    bool is_rejected = false;
    bool zoom_fit = true;
    bool zoom_full = false;
    std::string badge;

    bool in_gallery = false;
    std::string folder_name; /// empty before the first folder
    std::string photo_count;
    std::string empty_gallery; /// why there are no photos: "folder", "photos", "found" or nothing
    std::string search_text;
    std::string not_found;
    std::string sort_name;
    bool descending = true;
    bool sorts_by_sharpness = false;
    std::string sharpness_text; /// how much is calculated, or empty when nothing is missing
    bool is_measuring_sharpness = false;
    bool shows_all = false; /// photos of all known folders
    int filter_rating = 0;
    bool filter_picked = false;
    bool filter_unflagged = false;
    bool filter_rejected = false;
    std::string filter_edited; /// what the button says
    bool has_edited_filter = false;
    std::string filter_more;
    bool has_more_filter = false; /// one that has no place of its own
    bool is_filtered = false;
    bool folders_shown = true;
    bool with_subfolders = true;
    std::string position; /// of the photo in the gallery, "3 / 120"
    bool has_previous = false;
    bool has_next = false;

    std::string selection; /// how many photos are selected, when there are several
    bool can_paste = false; /// settings

    bool info_shown = false;
    std::string info_name; /// of the current photo, or empty
    bool info_edited = false;
    bool info_raw_jpeg = false;
    bool info_jpeg = false; /// without a raw photo
    std::vector<InfoRow> info_rows;

    std::string hidden_jpegs; /// how many are not shown, or empty
    bool can_tidy = false; /// some JPEGs can belong to the raw photos
    bool can_make_folder = false;
    std::string import_place; /// a camera or card that is connected, or empty
    std::string import_tip;

    bool own_title_bar = false;
    bool maximised = false;
    bool active = true; /// has the keyboard
    bool maximise_hovered = false;
    bool maximise_pressed = false;

    bool operator==(const WindowContent &) const = default;
};

/// Fills in what comes from the photo, the view and the gallery.
WindowContent describeWindow(const Texts & texts, const Editor & editor, const View & view, const Gallery & gallery,
    const std::vector<std::string> & folded);
void describeCurve(WindowContent & content, const Texts & texts, const CurveTool & tool);
void describeClipping(WindowContent & content, const Texts & texts, const model::RenderStatistics & statistics);
/// The steps of the crop tool replace those of the photo while it is open.
void describeCrop(WindowContent & content, const Texts & texts, const Editor & editor, const CropTool & tool);
void describeSpots(WindowContent & content, const Texts & texts, const Editor & editor, const SpotTool & tool);
/// Of the upright photo.
model::Size photoSize(const core::Document & document);
}
