#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>
#include <model/image.h>
#include "logic/actions.h"
#include "logic/texts.h"

namespace desktop
{
struct DialogRow
{
    std::string label;
    std::string value;
    bool is_strong = false;
    std::string note = {}; /// a third column, only in a list
    bool has_check = false; /// only in a list with a function for it
    bool is_on = false;
    bool is_partly = false; /// some of its tiles are on
    bool can_open = false; /// to show its tiles, only in a list with a function for it
    bool is_open = false;
    bool is_heading = false; /// of the rows below it, only in a list
    bool is_current = false; /// filled in by the dialog
    bool is_changed = false; /// the value is not the usual one
    std::string space = "0dp"; /// below it for its tiles, filled in by the dialog

    bool operator==(const DialogRow &) const = default;
};

/// A small picture below a row of a list.
struct DialogTile
{
    size_t picture = 0; /// its number for DialogList::want
    std::string name;
    std::string mark = {}; /// a few letters on the picture
    std::string note = {}; /// instead of the check
    bool is_on = false;

    bool operator==(const DialogTile &) const = default;
};

/// One of several pages of a dialog, which then keeps its size.
struct DialogTab
{
    std::string label;
    std::function<void()> action;
    bool is_on = false;

    bool operator==(const DialogTab & other) const { return label == other.label && is_on == other.is_on; }
};

struct DialogButton
{
    std::string label;
    std::function<void()> action;
    bool is_default = false; /// for Enter
    bool is_enabled = true;

    bool operator==(const DialogButton & other) const
    {
        return label == other.label && is_default == other.is_default && is_enabled == other.is_enabled;
    }
};

struct MenuItem
{
    std::string label;
    std::function<void()> action;
    std::string keys = {}; /// or another short note behind the label
    bool starts_group = false;
    bool is_chosen = false; /// in a list
    bool is_enabled = true;
    bool is_undone = false; /// a step of the history that is dimmed but can be chosen

    bool looksLike(const MenuItem & other) const
    {
        return label == other.label && keys == other.keys && starts_group == other.starts_group &&
            is_chosen == other.is_chosen && is_enabled == other.is_enabled && is_undone == other.is_undone;
    }
};

/// One setting in a dialog. It has the elements whose functions are there. They get what the user has entered, and the
/// next description has to contain it.
struct DialogField
{
    std::string label;
    std::string note = {}; /// below it
    std::string value = {}; /// only to read
    std::string choice = {}; /// the chosen item of the list
    std::function<std::vector<MenuItem>()> list = {};
    std::string text = {};
    std::string ending = {}; /// behind the text
    std::function<void(const std::string &)> enter = {};
    int number = 0; /// of the slider, 0 to 100
    std::function<void(int)> slide = {};
    bool is_on = false; /// the switch
    std::function<void(bool)> toggle = {};
    std::string button = {};
    std::function<void()> press = {}; /// the button
    bool is_long = false; /// the text. The first one has the keyboard when the dialog opens
};

/// Any number of rows that scroll. Only those that are seen are asked for.
struct DialogList
{
    std::string title; /// above it
    size_t most = 0; /// it has room for so many rows, up to a limit, also while there are fewer
    size_t count = 0;
    std::function<DialogRow(size_t)> row = {}; /// a strong one is a problem
    std::function<void(size_t)> toggle = {}; /// the check of a row
    std::function<void(size_t)> toggle_to = {}; /// with Shift: all from the last one to this
    bool is_tall = false; /// as many rows as the window has room for, instead of most
    std::function<void(size_t)> open = {}; /// opens or closes a row
    std::function<size_t(size_t)> tiles = {}; /// their number below a row. Cheap, because it is asked for all rows
    std::function<DialogTile(size_t, size_t)> tile = {}; /// of a row
    std::function<void(size_t, size_t)> toggle_tile = {};
    std::function<void(size_t, size_t)> toggle_to_tile = {}; /// with Shift: all from the last one to this
    std::optional<size_t> current = {}; /// the row that Enter opens
    std::function<void(int)> move = {}; /// up or down with the arrow keys
    /// The seen pictures that are missing, each time the list of them changes. They come back through Dialogs::addPicture().
    std::function<void(const std::vector<size_t> &)> want = {};
};

/// Two pictures one above the other, from the graphics chip.
struct DialogPictures
{
    struct Picture
    {
        std::string label;
        model::Size size; /// empty while it is not there
    };

    Picture upper;
    Picture lower;
};

/// One question or one task. Only the title and a button are always there.
struct DialogContent
{
    std::string title;
    bool is_wide = false; /// the rows and the list are beside the fields
    std::vector<std::string> lines = {};
    std::vector<DialogField> fields = {};
    std::string ending = {}; /// behind the text field
    std::string problem = {};
    std::optional<DialogPictures> pictures = {};
    std::vector<DialogRow> rows = {};
    std::optional<DialogList> list = {};
    std::optional<float> progress = {}; /// 0 to 1
    std::vector<DialogButton> buttons = {};
    std::function<void()> cancel = {}; /// for Escape
    std::vector<DialogTab> tabs = {};
    /// Gets every key while it is there. False when the dialog should use the key as always.
    std::function<bool(const KeyPress &)> catch_key = {};
};

using DescribeDialog = std::function<DialogContent(const Texts &)>;
}
