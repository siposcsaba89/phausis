#include "core/history.h"

#include <cassert>
#include <format>
#include <random>
#include <utility>

namespace core
{
namespace
{
constexpr std::string_view PRESET = "Preset: ";
}

GroupId randomGroupId()
{
    std::random_device random;
    uint64_t value = 0;
    while (value == 0)
        value = uint64_t(random()) << 32 | random();
    return GroupId(value);
}

HistoryEntry::HistoryEntry(std::shared_ptr<const model::EditState> state, Action action, Actor actor, GroupId group) :
    state(std::move(state)), action(action), label(labelOf(action)), actor(actor), group(group)
{
}

std::string presetLabel(std::string_view name)
{
    return std::string(PRESET).append(name);
}

std::string_view presetOf(std::string_view label)
{
    return label.starts_with(PRESET) ? label.substr(PRESET.size()) : std::string_view();
}

History::History(std::shared_ptr<const model::EditState> original)
{
    m_entries.emplace_back(std::move(original), Operation::Original);
}

History::History(std::vector<HistoryEntry> entries, size_t position) :
    m_entries(std::move(entries)), m_position(position)
{
    assert(m_position < m_entries.size());
}

const std::vector<HistoryEntry> & History::entries() const
{
    return m_entries;
}

size_t History::position() const
{
    return m_position;
}

const HistoryEntry & History::current() const
{
    return m_entries[m_position];
}

bool History::add(HistoryEntry entry)
{
    if (*entry.state == *current().state && entry.unknown_state_fields == current().unknown_state_fields)
        return false;
    m_entries.resize(m_position + 1);
    m_entries.push_back(std::move(entry));
    if (m_entries.size() > MAX_EDITS + 1)
        m_entries.erase(m_entries.begin() + 1, m_entries.end() - MAX_EDITS);
    m_position = m_entries.size() - 1;
    return true;
}

bool History::replaceOriginal(std::shared_ptr<const model::EditState> original)
{
    if (m_entries.size() > 1)
        return false;
    m_entries.front().state = std::move(original);
    return true;
}

bool History::undo()
{
    if (m_position == 0)
        return false;
    --m_position;
    return true;
}

bool History::redo()
{
    if (m_position + 1 == m_entries.size())
        return false;
    ++m_position;
    return true;
}

model::Result<void> History::goTo(size_t position)
{
    if (position >= m_entries.size())
        return std::unexpected(model::Error{model::ErrorCode::InvalidValue,
            std::format("position {} is not in the history, the last one is {}", position, m_entries.size() - 1)});
    m_position = position;
    return {};
}
}
