#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>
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

    bool operator==(const DialogRow &) const = default;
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
};

/// One setting in a dialog. It has the elements whose functions are there. They get what the user has entered, and the
/// next description has to contain it.
struct DialogField
{
    std::string label;
    std::string note = {}; /// below it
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
    std::vector<DialogRow> rows = {};
    std::optional<DialogList> list = {};
    std::optional<float> progress = {}; /// 0 to 1
    std::vector<DialogButton> buttons = {};
    std::function<void()> cancel = {}; /// for Escape
};

using DescribeDialog = std::function<DialogContent(const Texts &)>;
}
