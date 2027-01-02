#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "logic/actions.h"
#include "logic/controls.h"
#include "logic/crop_tool.h"
#include "logic/curve_tool.h"
#include "logic/editor.h"
#include "logic/gallery.h"
#include <logic/gradient_tool.h>
#include "logic/view.h"

namespace desktop
{
/// What a press in the photo does.
enum class Tool
{
    None, /// moves the photo
    Picker, /// sets the white balance
    Crop,
    Spots,
    Gradients
};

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
    std::string undo_hint;
    std::string redo_hint;
    bool can_change = false;
    bool can_mark = false;
    bool is_jpeg = false; /// the open photo, which can only be viewed
    std::vector<ControlSection> sections; /// above the curve, which is an element of its own
    ControlSection curve_section; /// without its control
    std::vector<ControlSection> sections_below;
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
    bool shows_before = false; /// the photo without its edits
    Tool tool = Tool::None;
    std::vector<ControlChoice> crop_ratios;
    std::string spot_count;
    std::string gradient_count;
    ControlSection gradient; /// the selected one: "linear", "radial" or without an id
    Control angle;
    ControlSection group; /// the section that is open alone, or without an id
    bool profile_changed = false;
    bool crop_changed = false;
    bool spots_changed = false;
    bool gradients_changed = false;
    Control slider; /// the one that the pointer moves, or without a name
    Control fine; /// the one whose small steps are open, or without a name
    std::string notice;
    std::string update_text;
    std::string update_yes;
    std::string update_no;
    std::string zoom_text;
    int rating = 0; /// of the open photo, or of the current one in the gallery
    std::string badge;

    bool in_gallery = false;
    std::string folder_name; /// empty before the first folder
    std::string photo_count;
    std::string empty_gallery; /// why there are no photos: "folder", "photos", "found" or nothing. Subfolders are something
    std::string search_text;
    std::string not_found;
    std::string sort_name;
    bool descending = true;
    std::string sort_order; /// "time", "name", "rating" or "sharpness"
    bool sorts_by_sharpness = false;
    std::string sharpness_text; /// how much is calculated, or empty when nothing is missing
    bool is_measuring_sharpness = false;
    int filter_rating = 0;
    std::string filter_edited; /// what the button says
    bool has_edited_filter = false;
    std::string filter_more;
    bool has_more_filter = false; /// one that has no place of its own
    bool is_filtered = false;
    bool folders_shown = true;
    std::string reading_text; /// how far the folders are read, or that the list is not complete, or empty
    bool is_reading = false;
    std::string position; /// of the photo in the gallery, "3 / 120"

    bool is_large = false; /// the large view of the gallery is open
    std::string large_name;
    std::string large_position; /// "12 of 340"
    std::string large_folder;
    std::string large_path; /// of the folder
    std::string large_date;
    std::string large_details; /// exposure, camera and lens in one line
    bool filmstrip_shown = false;
    float film_height = 0.0f; /// at 100 %
    std::string large_sign; /// why the picture is not the final one, or empty
    bool large_edited = false;
    std::string large_group; /// how many photos are in the group of the shown one, or its place in the open group, or empty
    bool large_group_open = false;

    bool is_side_by_side = false; /// some photos fill the window instead of the gallery
    std::string beside_position; /// "3 of 12", of the active one, or empty when all have a place

    bool is_choosing = false; /// taps choose photos, for a layout for fingers
    int chosen_count = 0;
    std::string chosen_text;
    bool is_searching = false; /// the search field is open, for a layout that hides it
    std::string marked_text; /// what the photo before has just got, or empty
    std::string marked_sign; /// the icon for it

    std::string selection; /// how many photos are selected, when there are several or a closed group
    bool selects_several = false;

    bool info_shown = false;
    std::string info_name; /// of the current photo, or empty
    bool info_edited = false;
    bool info_raw_jpeg = false;
    bool info_jpeg = false; /// without a raw photo
    std::vector<InfoRow> info_rows;

    std::string hidden_jpegs; /// how many are not shown, or empty
    bool can_tidy = false; /// some JPEGs can belong to the raw photos
    std::string import_place; /// a camera or card that is connected, or empty
    std::string import_tip;
    std::string import_label;
    std::string import_text; /// after one that ran in the background
    std::string import_show;
    std::string import_progress; /// such as 45%, empty when none runs in the background
    std::string export_tip;
    std::string export_label;
    std::string export_text; /// the same as for an import
    std::string export_show;
    std::string export_progress;
    bool has_export_news = false;

    bool own_title_bar = false;
    bool maximised = false;
    bool active = true; /// has the keyboard
    bool title_bar_hovered = false;
    bool maximise_hovered = false;
    bool maximise_pressed = false;

    ActionStates actions;

    bool operator==(const WindowContent &) const = default;
};

/// The names of the values in the RML files. The search text and the actions are bound in another way.
template <typename Visitor>
void forEachField(Visitor visit)
{
    visit("has_photo", &WindowContent::has_photo);
    visit("photo_name", &WindowContent::photo_name);
    visit("photo_details", &WindowContent::photo_details);
    visit("opening", &WindowContent::opening);
    visit("not_found", &WindowContent::not_found);
    visit("save_text", &WindowContent::save_text);
    visit("save_problem", &WindowContent::save_problem);
    visit("undo_hint", &WindowContent::undo_hint);
    visit("redo_hint", &WindowContent::redo_hint);
    visit("can_change", &WindowContent::can_change);
    visit("sections", &WindowContent::sections);
    visit("sections_below", &WindowContent::sections_below);
    visit("curve", &WindowContent::curve);
    visit("curve_section", &WindowContent::curve_section);
    visit("curve_input", &WindowContent::curve_input);
    visit("curve_output", &WindowContent::curve_output);
    visit("curve_background", &WindowContent::curve_background);
    visit("curve_shows_after", &WindowContent::curve_shows_after);
    visit("help", &WindowContent::help);
    visit("shadows_text", &WindowContent::shadows_text);
    visit("highlights_text", &WindowContent::highlights_text);
    visit("clips_shadows", &WindowContent::clips_shadows);
    visit("clips_highlights", &WindowContent::clips_highlights);
    visit("shows_before", &WindowContent::shows_before);
    visit("tool", &WindowContent::tool);
    visit("crop_ratios", &WindowContent::crop_ratios);
    visit("spot_count", &WindowContent::spot_count);
    visit("gradient_count", &WindowContent::gradient_count);
    visit("gradient", &WindowContent::gradient);
    visit("angle", &WindowContent::angle);
    visit("group", &WindowContent::group);
    visit("profile_changed", &WindowContent::profile_changed);
    visit("crop_changed", &WindowContent::crop_changed);
    visit("spots_changed", &WindowContent::spots_changed);
    visit("gradients_changed", &WindowContent::gradients_changed);
    visit("slider", &WindowContent::slider);
    visit("fine", &WindowContent::fine);
    visit("notice", &WindowContent::notice);
    visit("update_text", &WindowContent::update_text);
    visit("update_yes", &WindowContent::update_yes);
    visit("update_no", &WindowContent::update_no);
    visit("zoom_text", &WindowContent::zoom_text);
    visit("badge", &WindowContent::badge);
    visit("in_gallery", &WindowContent::in_gallery);
    visit("folder_name", &WindowContent::folder_name);
    visit("photo_count", &WindowContent::photo_count);
    visit("empty_gallery", &WindowContent::empty_gallery);
    visit("sort_name", &WindowContent::sort_name);
    visit("descending", &WindowContent::descending);
    visit("sort_order", &WindowContent::sort_order);
    visit("sorts_by_sharpness", &WindowContent::sorts_by_sharpness);
    visit("sharpness_text", &WindowContent::sharpness_text);
    visit("is_measuring_sharpness", &WindowContent::is_measuring_sharpness);
    visit("filter_rating", &WindowContent::filter_rating);
    visit("filter_edited", &WindowContent::filter_edited);
    visit("has_edited_filter", &WindowContent::has_edited_filter);
    visit("filter_more", &WindowContent::filter_more);
    visit("has_more_filter", &WindowContent::has_more_filter);
    visit("is_filtered", &WindowContent::is_filtered);
    visit("folders_shown", &WindowContent::folders_shown);
    visit("reading_text", &WindowContent::reading_text);
    visit("is_reading", &WindowContent::is_reading);
    visit("position", &WindowContent::position);
    visit("is_large", &WindowContent::is_large);
    visit("large_name", &WindowContent::large_name);
    visit("large_position", &WindowContent::large_position);
    visit("large_folder", &WindowContent::large_folder);
    visit("large_path", &WindowContent::large_path);
    visit("large_date", &WindowContent::large_date);
    visit("large_details", &WindowContent::large_details);
    visit("filmstrip_shown", &WindowContent::filmstrip_shown);
    visit("large_sign", &WindowContent::large_sign);
    visit("large_edited", &WindowContent::large_edited);
    visit("large_group", &WindowContent::large_group);
    visit("large_group_open", &WindowContent::large_group_open);
    visit("is_side_by_side", &WindowContent::is_side_by_side);
    visit("beside_position", &WindowContent::beside_position);
    visit("rating", &WindowContent::rating);
    visit("is_choosing", &WindowContent::is_choosing);
    visit("chosen_count", &WindowContent::chosen_count);
    visit("chosen_text", &WindowContent::chosen_text);
    visit("is_searching", &WindowContent::is_searching);
    visit("marked_text", &WindowContent::marked_text);
    visit("marked_sign", &WindowContent::marked_sign);
    visit("selection", &WindowContent::selection);
    visit("selects_several", &WindowContent::selects_several);
    visit("info_shown", &WindowContent::info_shown);
    visit("info_name", &WindowContent::info_name);
    visit("info_edited", &WindowContent::info_edited);
    visit("info_raw_jpeg", &WindowContent::info_raw_jpeg);
    visit("info_jpeg", &WindowContent::info_jpeg);
    visit("is_jpeg", &WindowContent::is_jpeg);
    visit("can_mark", &WindowContent::can_mark);
    visit("info_rows", &WindowContent::info_rows);
    visit("hidden_jpegs", &WindowContent::hidden_jpegs);
    visit("import_place", &WindowContent::import_place);
    visit("import_tip", &WindowContent::import_tip);
    visit("import_label", &WindowContent::import_label);
    visit("import_text", &WindowContent::import_text);
    visit("import_show", &WindowContent::import_show);
    visit("import_progress", &WindowContent::import_progress);
    visit("export_tip", &WindowContent::export_tip);
    visit("export_label", &WindowContent::export_label);
    visit("export_text", &WindowContent::export_text);
    visit("export_show", &WindowContent::export_show);
    visit("export_progress", &WindowContent::export_progress);
    visit("has_export_news", &WindowContent::has_export_news);
    visit("can_tidy", &WindowContent::can_tidy);
    visit("own_title_bar", &WindowContent::own_title_bar);
    visit("maximised", &WindowContent::maximised);
    visit("active", &WindowContent::active);
    visit("title_bar_hovered", &WindowContent::title_bar_hovered);
    visit("maximise_hovered", &WindowContent::maximise_hovered);
    visit("maximise_pressed", &WindowContent::maximise_pressed);
}

/// Fills in what comes from the photo, the view and the gallery. All sections are in one list.
WindowContent describeWindow(const Texts & texts, const Editor & editor, const View & view, const Gallery & gallery,
    const std::vector<std::string> & folded, const SectionOrder & order);
/// Takes the curve and the sections below it out of the list.
void splitSections(WindowContent & content);
/// After the sections were split.
void describeGroup(WindowContent & content, std::string_view id);
/// Without a name when it is not there.
Control controlNamed(const WindowContent & content, std::string_view name);
void describeCurve(WindowContent & content, const Texts & texts, const CurveTool & tool);
void describeClipping(WindowContent & content, const Texts & texts, const model::RenderStatistics & statistics);
/// The steps of the crop tool replace those of the photo while it is open.
void describeCrop(WindowContent & content, const Texts & texts, const Editor & editor, const CropTool & tool);
void describeGradients(WindowContent & content, const Texts & texts, const Editor & editor, const GradientTool & tool);
/// Of the upright photo.
model::Size photoSize(const core::Document & document);
}
