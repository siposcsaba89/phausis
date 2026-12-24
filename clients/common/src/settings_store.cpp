#include "common/settings_store.h"

#include <iterator>
#include <mutex>
#include <utility>
#include <core/file_system.h>
#include <log/log.h>

namespace common
{
struct SettingsStore::Waiting
{
    std::filesystem::path file;
    std::mutex writing;
    std::mutex mutex;
    std::vector<Change> changes; /// that are not in the file
};

SettingsStore::SettingsStore(std::filesystem::path file) : m_waiting(std::make_shared<Waiting>())
{
    m_waiting->file = std::move(file);
    core::DiskFileSystem disk;
    if (auto settings = readSettings(disk, m_waiting->file))
        m_now = std::move(*settings);
    else
    {
        m_was_read = false;
        logging::warning("The settings were not read: {}", settings.error().message);
    }
}

const std::filesystem::path & SettingsStore::file() const
{
    return m_waiting->file;
}

bool SettingsStore::wasRead() const
{
    return m_was_read;
}

const Settings & SettingsStore::now() const
{
    return m_now;
}

void SettingsStore::change(const Change & change)
{
    const Settings before = m_now;
    change(m_now);
    if (m_now == before && !isWaiting())
        return;
    {
        const std::lock_guard lock(m_waiting->mutex);
        m_waiting->changes.push_back(change);
    }
    if (auto written = write(*m_waiting))
        m_now = std::move(*written);
    tell(before);
}

void SettingsStore::changeLater(const Change & change, const std::function<void(std::function<void()>)> & run)
{
    const Settings before = m_now;
    change(m_now);
    {
        const std::lock_guard lock(m_waiting->mutex);
        m_waiting->changes.push_back(change);
    }
    run([waiting = m_waiting] { static_cast<void>(write(*waiting)); });
    tell(before);
}

void SettingsStore::subscribe(std::function<void()> listener)
{
    m_listeners.push_back(std::move(listener));
}

bool SettingsStore::isWaiting() const
{
    const std::lock_guard lock(m_waiting->mutex);
    return !m_waiting->changes.empty();
}

model::Result<Settings> SettingsStore::write(Waiting & waiting)
{
    const std::lock_guard writing(waiting.writing);
    std::vector<Change> changes;
    {
        const std::lock_guard lock(waiting.mutex);
        changes = std::exchange(waiting.changes, {});
    }
    core::DiskFileSystem disk;
    if (changes.empty()) // another thread was faster
        return readSettings(disk, waiting.file);
    auto written = changeSettings(disk, waiting.file, [&](Settings & settings) {
        for (const Change & change : changes)
            change(settings);
        return model::Result<void>();
    });
    if (!written)
    {
        logging::warning("The settings were not saved: {}", written.error().message);
        const std::lock_guard lock(waiting.mutex);
        waiting.changes.insert(waiting.changes.begin(), std::make_move_iterator(changes.begin()),
            std::make_move_iterator(changes.end()));
    }
    return written;
}

void SettingsStore::tell(const Settings & before)
{
    if (m_now == before)
        return;
    for (const std::function<void()> & listener : m_listeners)
        listener();
}
}
