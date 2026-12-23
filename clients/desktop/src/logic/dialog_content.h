#pragma once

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

/// One question or one task. Only the title and a button are always there.
struct DialogContent
{
    std::string title;
    std::vector<std::string> lines = {};
    std::string ending = {}; /// behind the text field
    std::string problem = {};
    std::vector<DialogRow> rows = {};
    std::optional<float> progress = {}; /// 0 to 1
    std::vector<DialogButton> buttons = {};
    std::function<void()> cancel = {}; /// for Escape
};

using DescribeDialog = std::function<DialogContent(const Texts &)>;

struct MenuItem
{
    std::string label;
    std::function<void()> action;
    std::string keys = {};
    bool starts_group = false;

    bool operator==(const MenuItem & other) const
    {
        return label == other.label && keys == other.keys && starts_group == other.starts_group;
    }
};
}
