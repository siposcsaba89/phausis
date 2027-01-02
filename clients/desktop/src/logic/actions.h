#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <optional>
#include <string_view>
#include <vector>

namespace desktop
{
struct KeyPress
{
    enum Special : uint32_t
    {
        Backspace = 8,
        Escape = 27,
        Return = 13,
        F11 = 0x10000,
        Left,
        Right,
        Up,
        Down,
        PageUp,
        PageDown,
        Home,
        End,
        F1,
        F2,
        F10,
        Menu,
        Delete,
        F3,
        F4,
        F5,
        F6,
        F7,
        F8,
        F9,
        F12
    };

    uint32_t key = 0; /// the lower-case letter of the user's keyboard layout, or a Special
    bool control = false;
    bool shift = false;
    bool alt = false;
};

/// What is held together with a key.
enum class With
{
    Nothing,
    Shift,
    Control,
    ControlShift,
    ControlAnyShift,
    Anything
};

struct Key
{
    uint32_t key = 0;
    With with = With::Nothing;

    bool operator==(const Key &) const = default;
};

/// Where the keys of an action work. Elsewhere they belong to the element that has the keyboard.
enum class Scope
{
    Everywhere,
    Gallery,
    Large, /// the large view of the gallery
    GalleryAndLarge,
    SideBySide, /// photos of the gallery next to each other
    WholeGallery, /// also with both views over it
    Editor,
    OnePhoto /// the editor and both views: wherever a photo can be zoomed
};

bool overlaps(Scope one, Scope other);

/// Where the user finds the keys of an action. Without an area nobody can change them.
enum class Area
{
    None,
    Program,
    Photos,
    Gallery,
    Editor
};

struct ActionInfo
{
    std::string_view name; /// also in the RML files
    Key key;
    Key other_key;
    Scope scope = Scope::Everywhere;
    bool while_typing = false; /// otherwise the keys belong to the text field
    bool repeats = false; /// while the key is held
    Area area = Area::None;
    bool in_large = true; /// false: not possible while the large view is open
};

/// Everything that a button or a key does, with the standard keys. See KeyTable for those of the user.
inline constexpr ActionInfo ACTIONS[] = {
    {.name = "open_folder", .key = {'o', With::Control}, .while_typing = true, .area = Area::Program},
    {.name = "open_photo", .key = {'o', With::ControlShift}, .while_typing = true, .area = Area::Program},
    {.name = "import", .key = {'i', With::Control}, .while_typing = true, .area = Area::Program},
    {.name = "export", .key = {'e', With::Control}, .while_typing = true, .area = Area::Program},
    {.name = "show_gallery", .key = {'g'}, .area = Area::Program},
    {.name = "show_editor", .key = {'e'}, .area = Area::Program},
    {.name = "undo", .key = {'z', With::Control}, .while_typing = true, .repeats = true, .area = Area::Program},
    {.name = "redo", .key = {'y', With::Control}, .other_key = {'z', With::ControlShift}, .while_typing = true, .repeats = true, .area = Area::Program},
    {.name = "show_history", .key = {'h', With::Control}, .scope = Scope::Editor, .while_typing = true, .area = Area::Editor},
    {.name = "cancel", .key = {KeyPress::Escape, With::Anything}, .while_typing = true},
    {.name = "dismiss_notice"},
    {.name = "show_import"},
    {.name = "dismiss_import"},
    {.name = "show_export"},
    {.name = "dismiss_export"},
    {.name = "accept_update"},
    {.name = "refuse_update"},
    {.name = "full_screen", .key = {KeyPress::F11, With::Anything}, .while_typing = true, .area = Area::Program},
    {.name = "open_manual", .key = {KeyPress::F1, With::Anything}, .while_typing = true, .area = Area::Program},
    {.name = "settings", .key = {',', With::Control}, .while_typing = true, .area = Area::Program},
    {.name = "problem_report", .area = Area::Program},
    {.name = "feedback", .area = Area::Program},
    {.name = "minimise"},
    {.name = "maximise"},
    {.name = "close"},

    {.name = "copy_settings", .key = {'c', With::Control}, .area = Area::Photos},
    {.name = "paste_settings", .key = {'v', With::Control}, .area = Area::Photos},
    {.name = "choose_settings", .key = {'v', With::ControlShift}, .area = Area::Photos},
    {.name = "rename", .key = {KeyPress::F2}, .area = Area::Photos},
    {.name = "recycle", .key = {KeyPress::Delete}, .area = Area::Photos},
    {.name = "menu", .key = {KeyPress::Menu, With::Anything}, .other_key = {KeyPress::F10, With::Shift}, .while_typing = true},
    {.name = "rate_0", .key = {'0'}, .area = Area::Photos}, /// takes the stars away
    {.name = "rate_1", .key = {'1'}, .area = Area::Photos},
    {.name = "rate_2", .key = {'2'}, .area = Area::Photos},
    {.name = "rate_3", .key = {'3'}, .area = Area::Photos},
    {.name = "rate_4", .key = {'4'}, .area = Area::Photos},
    {.name = "rate_5", .key = {'5'}, .area = Area::Photos},
    {.name = "pick", .key = {'p'}, .area = Area::Photos},
    {.name = "reject", .key = {'x'}, .area = Area::Photos},
    {.name = "unflag", .key = {'u'}, .area = Area::Photos},
    {.name = "toggle_pick"},
    {.name = "toggle_reject"},

    {.name = "search", .key = {'f', With::ControlAnyShift}, .while_typing = true, .area = Area::Program},
    {.name = "clear_search"},
    {.name = "toggle_folders", .key = {'b', With::ControlAnyShift}, .scope = Scope::Gallery, .while_typing = true, .area = Area::Gallery},
    {.name = "toggle_subfolders", .scope = Scope::Gallery, .area = Area::Gallery},
    {.name = "toggle_info", .key = {'i'}, .scope = Scope::GalleryAndLarge, .area = Area::Gallery},
    {.name = "new_folder", .key = {'n', With::ControlShift}, .while_typing = true, .area = Area::Gallery, .in_large = false},
    {.name = "collapse_folders"},
    {.name = "tidy_jpegs"},
    {.name = "open_parent", .key = {KeyPress::Backspace}, .scope = Scope::Gallery, .area = Area::Gallery},
    {.name = "show_inside", .scope = Scope::Gallery, .area = Area::Gallery},
    {.name = "stop_reading"},
    {.name = "read_again", .key = {KeyPress::F5}, .scope = Scope::Gallery, .area = Area::Gallery},
    {.name = "group_photos", .scope = Scope::Gallery, .area = Area::Gallery},
    {.name = "toggle_group", .key = {'b'}, .scope = Scope::GalleryAndLarge, .area = Area::Gallery},
    {.name = "ungroup", .scope = Scope::GalleryAndLarge, .area = Area::Gallery},
    {.name = "show_folder", .scope = Scope::Gallery, .area = Area::Gallery},
    {.name = "show_all", .scope = Scope::Gallery, .area = Area::Gallery},
    {.name = "filter_picked", .scope = Scope::Gallery, .area = Area::Gallery},
    {.name = "filter_unflagged", .scope = Scope::Gallery, .area = Area::Gallery},
    {.name = "filter_rejected", .scope = Scope::Gallery, .area = Area::Gallery},
    {.name = "clear_filter", .scope = Scope::Gallery, .area = Area::Gallery},
    {.name = "reverse_order", .scope = Scope::Gallery, .area = Area::Gallery},
    {.name = "measure_sharpness"},
    {.name = "stop_measuring"},
    {.name = "screen_colours"},
    {.name = "open_selected", .key = {KeyPress::Return}, .scope = Scope::WholeGallery},
    {.name = "large_view", .key = {' '}, .scope = Scope::GalleryAndLarge, .area = Area::Gallery}, /// opens and closes it
    {.name = "large_previous", .key = {KeyPress::Left}, .other_key = {KeyPress::Up}, .scope = Scope::Large, .repeats = true},
    {.name = "large_next", .key = {KeyPress::Right}, .other_key = {KeyPress::Down}, .scope = Scope::Large, .repeats = true},
    {.name = "large_first", .key = {KeyPress::Home}, .scope = Scope::Large},
    {.name = "large_last", .key = {KeyPress::End}, .scope = Scope::Large},
    {.name = "large_zoom", .key = {'z'}, .scope = Scope::Large, .area = Area::Gallery},
    {.name = "toggle_filmstrip", .key = {'f'}, .scope = Scope::Large, .area = Area::Gallery},
    {.name = "next_after_mark", .scope = Scope::Large, .area = Area::Gallery},
    {.name = "side_by_side", .key = {'c'}, .scope = Scope::WholeGallery, .area = Area::Gallery}, /// opens and closes it
    {.name = "beside_left", .key = {KeyPress::Left}, .scope = Scope::SideBySide},
    {.name = "beside_right", .key = {KeyPress::Right}, .scope = Scope::SideBySide},
    {.name = "beside_previous", .key = {KeyPress::Up}, .scope = Scope::SideBySide, .repeats = true},
    {.name = "beside_next", .key = {KeyPress::Down}, .scope = Scope::SideBySide, .repeats = true},
    {.name = "beside_zoom", .key = {'z'}, .scope = Scope::SideBySide, .area = Area::Gallery},
    {.name = "take_out"}, /// of the photos side by side, with the key of "recycle"
    {.name = "go_left", .key = {KeyPress::Left}, .scope = Scope::Gallery, .repeats = true},
    {.name = "go_right", .key = {KeyPress::Right}, .scope = Scope::Gallery, .repeats = true},
    {.name = "go_up", .key = {KeyPress::Up}, .scope = Scope::Gallery, .repeats = true},
    {.name = "go_down", .key = {KeyPress::Down}, .scope = Scope::Gallery, .repeats = true},
    {.name = "go_page_up", .key = {KeyPress::PageUp}, .scope = Scope::Gallery, .repeats = true},
    {.name = "go_page_down", .key = {KeyPress::PageDown}, .scope = Scope::Gallery, .repeats = true},
    {.name = "go_first", .key = {KeyPress::Home}, .scope = Scope::Gallery},
    {.name = "go_last", .key = {KeyPress::End}, .scope = Scope::Gallery},
    {.name = "select_left", .key = {KeyPress::Left, With::Shift}, .scope = Scope::Gallery, .repeats = true},
    {.name = "select_right", .key = {KeyPress::Right, With::Shift}, .scope = Scope::Gallery, .repeats = true},
    {.name = "select_up", .key = {KeyPress::Up, With::Shift}, .scope = Scope::Gallery, .repeats = true},
    {.name = "select_down", .key = {KeyPress::Down, With::Shift}, .scope = Scope::Gallery, .repeats = true},
    {.name = "select_page_up", .key = {KeyPress::PageUp, With::Shift}, .scope = Scope::Gallery, .repeats = true},
    {.name = "select_page_down", .key = {KeyPress::PageDown, With::Shift}, .scope = Scope::Gallery, .repeats = true},
    {.name = "select_first", .key = {KeyPress::Home, With::Shift}, .scope = Scope::Gallery},
    {.name = "select_last", .key = {KeyPress::End, With::Shift}, .scope = Scope::Gallery},
    {.name = "select_all", .key = {'a', With::Control}, .scope = Scope::Gallery, .area = Area::Gallery},
    {.name = "clear_selection"},
    {.name = "choose_photos"}, /// begins and ends it, in a layout for fingers

    {.name = "previous", .key = {KeyPress::Left}, .scope = Scope::Editor, .repeats = true, .area = Area::Editor},
    {.name = "next", .key = {KeyPress::Right}, .scope = Scope::Editor, .repeats = true, .area = Area::Editor},
    {.name = "zoom_fit", .key = {'0', With::ControlAnyShift}, .while_typing = true, .area = Area::Editor},
    {.name = "zoom_full", .key = {'1', With::ControlAnyShift}, .while_typing = true, .area = Area::Editor},
    {.name = "toggle_zoom", .key = {'z'}, .scope = Scope::Editor, .area = Area::Editor},
    {.name = "toggle_map", .key = {'m'}, .scope = Scope::OnePhoto, .area = Area::Editor},
    {.name = "mark_clipping", .key = {'j'}, .scope = Scope::Editor, .area = Area::Editor},
    {.name = "count_visible", .scope = Scope::Editor, .area = Area::Editor},
    {.name = "show_before", .key = {'y'}, .other_key = {'\\'}, .scope = Scope::Editor, .area = Area::Editor},
    {.name = "compare", .key = {'y', With::Shift}, .scope = Scope::Editor, .area = Area::Editor},
    {.name = "reset_all", .scope = Scope::Editor, .area = Area::Editor},
    {.name = "pick_white_balance", .key = {'w'}, .scope = Scope::Editor, .area = Area::Editor},
    {.name = "auto_white_balance", .scope = Scope::Editor, .area = Area::Editor},
    {.name = "turn_left", .key = {'r', With::Shift}, .scope = Scope::Editor, .area = Area::Editor},
    {.name = "turn_right", .key = {'r'}, .scope = Scope::Editor, .area = Area::Editor},
    {.name = "adjust"},
    {.name = "crop"},
    {.name = "toggle_crop", .key = {'c'}, .scope = Scope::Editor, .area = Area::Editor},
    {.name = "spots"},
    {.name = "toggle_spots", .key = {'q'}, .scope = Scope::Editor, .area = Area::Editor},
    {.name = "toggle_circles", .key = {'h'}, .scope = Scope::Editor, .area = Area::Editor},
    {.name = "remove_spot"}, /// also with the key of "recycle" while the tool is open
    {.name = "gradients"},
    {.name = "toggle_gradients", .key = {'l'}, .scope = Scope::Editor, .area = Area::Editor},
    {.name = "draw_linear_gradient"},
    {.name = "draw_radial_gradient"},
    {.name = "gradient_outside"},
    {.name = "remove_gradient"}, /// as remove_spot
    {.name = "swap_crop_sides"},
    {.name = "reset_crop"},
    {.name = "cancel_crop"},
    {.name = "finish_crop", .key = {KeyPress::Return}, .scope = Scope::Editor},
};

/// One of the table. Another name does not compile.
class Action
{
public:
    consteval Action(const char * name) : m_index(indexOf(name))
    {
        if (m_index == std::size(ACTIONS))
            throw "no such action";
    }
    static std::optional<Action> find(std::string_view name);
    static constexpr size_t COUNT = std::size(ACTIONS);
    /// In the order of the table.
    static Action at(size_t index) { return Action(index); }

    const ActionInfo & info() const { return ACTIONS[m_index]; }
    size_t index() const { return m_index; }
    bool operator==(const Action &) const = default;
private:
    explicit constexpr Action(size_t index) : m_index(index) {}
    static constexpr size_t indexOf(std::string_view name)
    {
        size_t index = 0;
        while (index < std::size(ACTIONS) && ACTIONS[index].name != name)
            ++index;
        return index;
    }

    size_t m_index;
};

bool fits(const Key & key, const KeyPress & press);

/// What a button shows.
struct ActionState
{
    bool is_on = false;
    bool is_enabled = true;

    bool operator==(const ActionState &) const = default;
};
using ActionStates = std::array<ActionState, std::size(ACTIONS)>;

/// What the actions do. Each part of the window adds its own.
class Actions
{
public:
    struct Behaviour
    {
        std::function<void()> run;
        std::function<bool()> is_on = nullptr;
        /// Only for the button. A key runs the action nevertheless, because it can say why it is not possible.
        std::function<bool()> is_enabled = nullptr;
    };

    void add(Action action, Behaviour behaviour);
    void run(Action action) const;
    ActionState state(Action action) const;
    ActionStates states() const;
    /// The names of those that nobody has added.
    std::vector<std::string_view> missing() const;
private:
    std::array<Behaviour, std::size(ACTIONS)> m_behaviours;
};
}
