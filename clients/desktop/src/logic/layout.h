#pragma once

#include <span>
#include <string_view>
#include <model/image.h>

namespace desktop
{
/// An action, a value of WindowContent or an event of Ui that a layout does not offer.
struct LeftOut
{
    std::string_view name;
    std::string_view reason;
};

struct Layout
{
    std::string_view name;
    std::string_view text; /// the key of its name for the user
    std::string_view folder; /// of its main.rml, in the folder of the program
    bool for_touch = false;
    model::Size smallest{820, 520}; /// in dp. A smaller window draws everything smaller where the system decides about its size
    std::span<const LeftOut> left_out; /// besides LEFT_OUT_EVERYWHERE
};

struct Device
{
    bool is_touch = false; /// fingers are the usual way to use it
};

inline constexpr std::string_view IN_MENU = "in the context menu";
inline constexpr std::string_view IN_LIST = "in the list of a button";
inline constexpr std::string_view BY_KEY = "only for the keyboard";
inline constexpr std::string_view SWITCHED = "one button opens and closes it";
inline constexpr std::string_view FOR_FINGERS = "for a layout with one open section and fingers";
inline constexpr std::string_view SWIPE = "a swipe";
inline constexpr std::string_view LATER = "the tool for fingers is not built yet";
inline constexpr std::string_view NO_LABEL = "fingers do not show labels";

inline constexpr LeftOut LEFT_OUT_EVERYWHERE[] = {
    {"choose_settings", IN_MENU}, {"rename", IN_MENU}, {"recycle", IN_MENU}, {"ungroup", IN_MENU},
    {"rate_0", IN_MENU}, {"rate_1", IN_MENU}, {"rate_2", IN_MENU}, {"rate_3", IN_MENU}, {"rate_4", IN_MENU}, {"rate_5", IN_MENU},
    {"pick", IN_MENU}, {"reject", IN_MENU}, {"unflag", IN_MENU},
    {"open_manual", IN_LIST}, {"problem_report", IN_LIST}, {"feedback", IN_LIST},
    {"full_screen", "in the settings"},
    {"menu", "right click, or a finger that rests"},
    {"open_selected", "double click"},
    {"cancel", BY_KEY}, {"open_parent", BY_KEY},
    {"large_first", BY_KEY}, {"large_last", BY_KEY}, {"beside_left", BY_KEY}, {"beside_right", BY_KEY},
    {"go_left", BY_KEY}, {"go_right", BY_KEY}, {"go_up", BY_KEY}, {"go_down", BY_KEY},
    {"go_page_up", BY_KEY}, {"go_page_down", BY_KEY}, {"go_first", BY_KEY}, {"go_last", BY_KEY},
    {"select_left", BY_KEY}, {"select_right", BY_KEY}, {"select_up", BY_KEY}, {"select_down", BY_KEY},
    {"select_page_up", BY_KEY}, {"select_page_down", BY_KEY}, {"select_first", BY_KEY}, {"select_last", BY_KEY},
};

inline constexpr LeftOut LEFT_OUT_ON_COMPUTER[] = {
    {"toggle_crop", "the button has crop"}, {"toggle_spots", "the button has spots"}, {"toggle_gradients", "the button has gradients"},
    {"toggle_zoom", "the buttons have zoom_fit and zoom_full"},
    {"group", FOR_FINGERS}, {"open_group", FOR_FINGERS}, {"reset_group", FOR_FINGERS},
    {"profile_changed", FOR_FINGERS}, {"crop_changed", FOR_FINGERS}, {"spots_changed", FOR_FINGERS},
    {"has_export_news", "the button is always there"}, {"slider", FOR_FINGERS}, {"fine", FOR_FINGERS}, {"step", FOR_FINGERS},
    {"resize_spot", "the wheel"}, {"remove_curve_point", BY_KEY},
    {"search", "the search field is always visible"}, {"is_searching", "the search field is always visible"},
    {"choose_photos", FOR_FINGERS}, {"is_choosing", FOR_FINGERS}, {"chosen_count", FOR_FINGERS}, {"chosen_text", FOR_FINGERS},
    {"marked_text", FOR_FINGERS}, {"marked_sign", FOR_FINGERS},
    {"sort_order", IN_LIST}, {"sort_by", IN_LIST},
    {"picture_size", "the slider"}, {"choose_picture_size", "the slider"},
    {"toggle_star", "one element has all stars"}, {"toggle_flag", "the buttons have toggle_pick and toggle_reject"}, {"press_beside", "the buttons are for the active photo"},
};

inline constexpr LeftOut LEFT_OUT_FOR_FINGERS[] = {
    {"adjust", "a name of the tools, or closing the open one"}, {"crop", SWITCHED}, {"spots", SWITCHED},
    {"zoom_fit", SWITCHED}, {"zoom_full", SWITCHED},
    {"toggle_map", IN_LIST}, {"toggle_section", "one section is open or none"},
    {"photo_details", "no room"}, {"undo_hint", NO_LABEL}, {"redo_hint", NO_LABEL},
    {"clear_selection", "closing the choosing"}, {"take_out", "tapping the photo again"}, {"selection", "chosen_text"},
    {"selects_several", "chosen_count"},
    {"copy_settings", IN_LIST}, {"toggle_group", IN_LIST}, {"large_group_open", IN_LIST}, {"toggle_filmstrip", IN_LIST},
    {"settings", IN_LIST}, {"screen_colours", IN_LIST}, {"tidy_jpegs", IN_LIST}, {"can_tidy", IN_LIST},
    {"hidden_jpegs", "no room"}, {"import_tip", NO_LABEL}, {"import_label", NO_LABEL}, {"export_tip", NO_LABEL}, {"export_label", NO_LABEL}, {"large_folder", "no room"}, {"large_path", "no room"},
    {"toggle_subfolders", "show_inside is for the shown folder"}, {"collapse_folders", "no room"}, {"beside_position", "no room"},
    {"large_previous", SWIPE}, {"large_next", SWIPE},
    {"beside_previous", "press_beside"}, {"beside_next", "press_beside"},
    {"sort_name", "sort_order"}, {"sorts_by_sharpness", "sort_order"}, {"cell_size", "picture_size"},
    {"title_bar_hovered", "nothing hovers"},
    {"gradients", LATER}, {"toggle_gradients", LATER}, {"draw_linear_gradient", LATER}, {"draw_radial_gradient", LATER},
    {"gradient_outside", LATER}, {"remove_gradient", LATER}, {"gradient", LATER}, {"gradient_count", LATER},
};

/// The first one is used where no other fits.
inline constexpr Layout LAYOUTS[] = {
    {.name = "computer", .text = "layout.computer", .folder = "ui", .left_out = LEFT_OUT_ON_COMPUTER},
    {.name = "touch", .text = "layout.touch", .folder = "ui/touch", .for_touch = true, .smallest = {600, 520}, .left_out = LEFT_OUT_FOR_FINGERS},
};

/// What C++ looks for. Every document must have all of them.
inline constexpr const char * ELEMENTS[] = {
    "#topbar", "#history-button", "#search", "#zoom-frame", "#label", "#help",
    ".canvas photo#photo", "photo#behind", "crop#crop", "spots#spots", "gradients#gradients", "histogram#histogram", ".settings curve#curve",
    "#map .visible", "#map photo", "#compare-line", "#side-before", "#side-after",
    "#gallery .cells", "#folders", "#tree .rows", "#folders-edge", "#folder-tip",
    "#large-top", "#large-photo .overview", "#filmstrip", "#beside-top", "#beside-photos .overview",
};

inline constexpr std::string_view AUTOMATIC_LAYOUT = "automatic";

/// The choice is the name of a layout or automatic.
bool isLayoutChoice(std::string_view choice, std::span<const Layout> layouts = LAYOUTS);
/// The layout in use. An unknown choice, perhaps of a newer version, counts as automatic.
const Layout & layoutFor(std::string_view choice, const Device & device, std::span<const Layout> layouts = LAYOUTS);
}
