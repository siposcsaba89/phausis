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
        Delete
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
};

/// Where the keys of an action work. Elsewhere they belong to the element that has the keyboard.
enum class Scope
{
    Everywhere,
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
};

/// Everything that a button or a key does.
inline constexpr ActionInfo ACTIONS[] = {
    {.name = "open_folder", .key = {'o', With::Control}, .while_typing = true},
    {.name = "open_photo", .key = {'o', With::ControlShift}, .while_typing = true},
    {.name = "import", .key = {'i', With::Control}, .while_typing = true},
    {.name = "export", .key = {'e', With::Control}, .while_typing = true},
    {.name = "show_gallery", .key = {'g'}},
    {.name = "show_editor", .key = {'e'}},
    {.name = "undo", .key = {'z', With::Control}, .while_typing = true, .repeats = true},
    {.name = "redo", .key = {'y', With::Control}, .other_key = {'z', With::ControlShift}, .while_typing = true, .repeats = true},
    {.name = "show_history", .key = {'h', With::Control}, .scope = Scope::Editor, .while_typing = true},
    {.name = "cancel", .key = {KeyPress::Escape, With::Anything}, .while_typing = true},
    {.name = "dismiss_notice"},
    {.name = "full_screen", .key = {KeyPress::F11, With::Anything}, .while_typing = true},
    {.name = "open_manual", .key = {KeyPress::F1, With::Anything}, .while_typing = true},
    {.name = "problem_report"},
    {.name = "minimise"},
    {.name = "maximise"},
    {.name = "close"},

    {.name = "copy_settings", .key = {'c', With::Control}},
    {.name = "paste_settings", .key = {'v', With::Control}},
    {.name = "choose_settings", .key = {'v', With::ControlShift}},
    {.name = "rename", .key = {KeyPress::F2}},
    {.name = "recycle", .key = {KeyPress::Delete}},
    {.name = "menu", .key = {KeyPress::Menu, With::Anything}, .other_key = {KeyPress::F10, With::Shift}, .while_typing = true},
    {.name = "rate_0", .key = {'0'}}, /// takes the stars away
    {.name = "rate_1", .key = {'1'}},
    {.name = "rate_2", .key = {'2'}},
    {.name = "rate_3", .key = {'3'}},
    {.name = "rate_4", .key = {'4'}},
    {.name = "rate_5", .key = {'5'}},
    {.name = "pick", .key = {'p'}},
    {.name = "reject", .key = {'x'}},
    {.name = "unflag", .key = {'u'}},
    {.name = "toggle_pick"},
    {.name = "toggle_reject"},

    {.name = "search", .key = {'f', With::ControlAnyShift}, .while_typing = true},
    {.name = "clear_search"},
    {.name = "toggle_folders", .key = {'b', With::ControlAnyShift}, .scope = Scope::Gallery, .while_typing = true},
    {.name = "toggle_subfolders"},
    {.name = "toggle_info", .key = {'i'}, .scope = Scope::Gallery},
    {.name = "new_folder", .key = {'n', With::ControlShift}, .while_typing = true},
    {.name = "collapse_folders"},
    {.name = "tidy_jpegs"},
    {.name = "show_folder"},
    {.name = "show_all"},
    {.name = "filter_picked"},
    {.name = "filter_unflagged"},
    {.name = "filter_rejected"},
    {.name = "clear_filter"},
    {.name = "reverse_order"},
    {.name = "measure_sharpness"},
    {.name = "stop_measuring"},
    {.name = "screen_colours"},
    {.name = "open_selected", .key = {KeyPress::Return}, .scope = Scope::Gallery},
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
    {.name = "select_all", .key = {'a', With::Control}, .scope = Scope::Gallery},
    {.name = "clear_selection"},

    {.name = "previous", .key = {KeyPress::Left}, .scope = Scope::Editor, .repeats = true},
    {.name = "next", .key = {KeyPress::Right}, .scope = Scope::Editor, .repeats = true},
    {.name = "zoom_fit", .key = {'0', With::ControlAnyShift}, .while_typing = true},
    {.name = "zoom_full", .key = {'1', With::ControlAnyShift}, .while_typing = true},
    {.name = "toggle_zoom", .key = {'z'}, .scope = Scope::Editor},
    {.name = "toggle_map", .key = {'m'}, .scope = Scope::Editor},
    {.name = "mark_clipping", .key = {'j'}, .scope = Scope::Editor},
    {.name = "count_visible"},
    {.name = "show_before", .key = {'y'}, .other_key = {'\\'}, .scope = Scope::Editor},
    {.name = "compare", .key = {'y', With::Shift}, .scope = Scope::Editor},
    {.name = "reset_all"},
    {.name = "pick_white_balance", .key = {'w'}, .scope = Scope::Editor},
    {.name = "auto_white_balance"},
    {.name = "turn_left", .key = {'r', With::Shift}, .scope = Scope::Editor},
    {.name = "turn_right", .key = {'r'}, .scope = Scope::Editor},
    {.name = "adjust"},
    {.name = "crop"},
    {.name = "toggle_crop", .key = {'c'}, .scope = Scope::Editor},
    {.name = "spots"},
    {.name = "toggle_spots", .key = {'q'}, .scope = Scope::Editor},
    {.name = "toggle_circles", .key = {'h'}, .scope = Scope::Editor},
    {.name = "remove_spot"}, /// also with the key of "recycle" while the tool is open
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
    static std::optional<Action> find(const KeyPress & press, Scope scope, bool typing);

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
    ActionStates states() const;
    /// The names of those that nobody has added.
    std::vector<std::string_view> missing() const;
private:
    std::array<Behaviour, std::size(ACTIONS)> m_behaviours;
};
}
