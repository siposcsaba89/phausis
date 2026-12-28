#pragma once

#include <span>
#include <string_view>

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
    std::string_view folder; /// of its main.rml, in the folder of the program
    bool for_touch = false;
    std::span<const LeftOut> left_out;
};

struct Device
{
    bool is_touch = false; /// fingers are the usual way to use it
};

inline constexpr std::string_view IN_MENU = "in the context menu";
inline constexpr std::string_view IN_HELP = "in the list of the help button";
inline constexpr std::string_view BY_KEY = "only for the keyboard";

inline constexpr LeftOut LEFT_OUT_ON_COMPUTER[] = {
    {"choose_settings", IN_MENU}, {"rename", IN_MENU}, {"recycle", IN_MENU}, {"ungroup", IN_MENU},
    {"rate_0", IN_MENU}, {"rate_1", IN_MENU}, {"rate_2", IN_MENU}, {"rate_3", IN_MENU}, {"rate_4", IN_MENU}, {"rate_5", IN_MENU},
    {"pick", IN_MENU}, {"reject", IN_MENU}, {"unflag", IN_MENU},
    {"open_manual", IN_HELP}, {"problem_report", IN_HELP},
    {"full_screen", "in the settings"},
    {"menu", "right click"},
    {"open_selected", "double click"},
    {"search", "the search field is always visible"},
    {"toggle_crop", "the button has crop"}, {"toggle_spots", "the button has spots"},
    {"toggle_zoom", "the buttons have zoom_fit and zoom_full"},
    {"cancel", BY_KEY}, {"open_parent", BY_KEY}, {"select_all", BY_KEY},
    {"large_first", BY_KEY}, {"large_last", BY_KEY}, {"beside_left", BY_KEY}, {"beside_right", BY_KEY},
    {"go_left", BY_KEY}, {"go_right", BY_KEY}, {"go_up", BY_KEY}, {"go_down", BY_KEY},
    {"go_page_up", BY_KEY}, {"go_page_down", BY_KEY}, {"go_first", BY_KEY}, {"go_last", BY_KEY},
    {"select_left", BY_KEY}, {"select_right", BY_KEY}, {"select_up", BY_KEY}, {"select_down", BY_KEY},
    {"select_page_up", BY_KEY}, {"select_page_down", BY_KEY}, {"select_first", BY_KEY}, {"select_last", BY_KEY},
};

/// The first one is used where no other fits.
inline constexpr Layout LAYOUTS[] = {
    {.name = "computer", .folder = "ui", .left_out = LEFT_OUT_ON_COMPUTER},
};

/// What C++ looks for. Every document must have all of them.
inline constexpr const char * ELEMENTS[] = {
    "#topbar", "#history-button", "#search", "#label", "#help",
    ".canvas photo#photo", "photo#behind", "crop#crop", "spots#spots", "histogram#histogram", ".settings curve#curve",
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
