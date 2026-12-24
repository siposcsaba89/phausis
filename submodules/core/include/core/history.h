#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <model/edit.h>
#include <model/error.h>
#include "core/action.h"

namespace core
{
enum class Actor
{
    Program,
    User,
    Ai
};

enum class GroupId : uint64_t
{
    None = 0
};

GroupId randomGroupId();

/// Who makes a change, and which changes to other photos belong to it.
struct Origin
{
    Origin(Actor actor, GroupId group = GroupId::None) : actor(actor), group(group) {}

    Actor actor;
    GroupId group;
};

struct HistoryEntry
{
    HistoryEntry() = default;
    HistoryEntry(std::shared_ptr<const model::EditState> state, Action action, Actor actor = Actor::Program,
        GroupId group = GroupId::None);

    std::shared_ptr<const model::EditState> state;
    /// Empty when the saved file has none or one of a newer version, which is then in unknown_fields.
    std::optional<Action> action;
    std::string label; /// in English, as it was when the step was made
    Actor actor = Actor::Program;
    GroupId group = GroupId::None; /// shared by the entries one change added to several photos
    /// What a saved file holds beyond the fields of this version, as JSON text. Empty: nothing.
    std::string unknown_fields = {};
    std::string unknown_state_fields = {};
};

/// The label of a step that gave a photo the settings of this preset.
std::string presetLabel(std::string_view name);
/// Empty when the label is another one.
std::string_view presetOf(std::string_view label);

class History
{
public:
    static constexpr size_t MAX_EDITS = 100; /// not counting entry 0

    explicit History(std::shared_ptr<const model::EditState> original);
    /// The position must be the one of an entry.
    History(std::vector<HistoryEntry> entries, size_t position);

    const std::vector<HistoryEntry> & entries() const;
    size_t position() const;
    const HistoryEntry & current() const;

    /// Returns false when the state is the current one. Then nothing changes, and undone entries stay.
    bool add(HistoryEntry entry);
    /// Returns false after the first edit.
    bool replaceOriginal(std::shared_ptr<const model::EditState> original);
    bool undo();
    bool redo();
    model::Result<void> goTo(size_t position);
private:
    std::vector<HistoryEntry> m_entries;
    size_t m_position = 0;
};
}
