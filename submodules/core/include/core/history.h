#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <model/edit.h>
#include <model/error.h>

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

struct HistoryEntry
{
    std::shared_ptr<const model::EditState> state;
    std::string label;
    Actor actor = Actor::Program;
    GroupId group = GroupId::None; /// shared by the entries one change added to several photos
};

class History
{
public:
    static constexpr size_t MAX_EDITS = 100; /// not counting entry 0

    explicit History(std::shared_ptr<const model::EditState> original);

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
