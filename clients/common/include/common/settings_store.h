#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <vector>
#include "common/settings.h"

namespace common
{
/// The settings of a running program. It keeps what it has read, and each change goes into the file as that is then, so what
/// another program has written meanwhile stays. Belongs to one thread.
class SettingsStore
{
public:
    /// Must own all it uses: it runs again later when the file could not be written.
    using Change = std::function<void(Settings &)>;

    /// The defaults when the file cannot be read.
    explicit SettingsStore(std::filesystem::path file);

    const std::filesystem::path & file() const;
    /// Whether now() began with what is in the file, or with the defaults when there is none.
    bool wasRead() const;
    const Settings & now() const;
    /// Changes and writes. A change that could not be written is written with the next one.
    void change(const Change & change);
    /// The same, but another thread writes: the function gets what it has to do.
    void changeLater(const Change & change, const std::function<void(std::function<void()>)> & run);
    /// Called after each change, also after one that another program has made and that was found when writing.
    void subscribe(std::function<void()> listener);
private:
    struct Waiting;

    static model::Result<Settings> write(Waiting & waiting);
    bool isWaiting() const;
    void tell(const Settings & before);

    std::shared_ptr<Waiting> m_waiting; /// also of a thread that still writes
    Settings m_now;
    bool m_was_read = true;
    std::vector<std::function<void()>> m_listeners;
};
}
