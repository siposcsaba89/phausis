#include "system/folders.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <map>
#include <mutex>
#include <set>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <picked/documents.h>
#include <system/return_android.h>
#endif

namespace fs = std::filesystem;

namespace desktop::system
{
namespace
{
using Clock = std::chrono::steady_clock;

constexpr std::chrono::milliseconds QUIET{400};
constexpr std::chrono::milliseconds LONGEST{2000};
constexpr size_t MOST_CHANGES = 20'000;
constexpr uint32_t CHANGES = IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_CLOSE_WRITE | IN_DELETE_SELF | IN_MOVE_SELF;

struct Watch
{
    fs::path folder;
    WatchOptions options;
    std::function<void(FolderChanges)> on_change;
    bool is_ended = false;

    std::set<fs::path> files;
    std::set<fs::path> folders;
    bool lost_track = false;
    std::optional<Clock::time_point> first;
    Clock::time_point last;

    void note()
    {
        last = Clock::now();
        if (!first)
            first = last;
    }
    void loseTrack()
    {
        lost_track = true;
        note();
    }
    Clock::time_point due() const
    {
        return std::min(last + QUIET, *first + LONGEST);
    }
    FolderChanges takeChanges()
    {
        first.reset();
        FolderChanges changes{{files.begin(), files.end()}, {folders.begin(), folders.end()}, lost_track};
        files.clear();
        folders.clear();
        lost_track = false;
        return changes;
    }
};
using WatchPtr = std::shared_ptr<Watch>;

/// Linux watches single folders and gives each one number, however many watches it belongs to.
struct Place
{
    WatchPtr watch;
    fs::path folder;
};

bool isInside(const fs::path & around, const fs::path & folder)
{
    return std::ranges::mismatch(around, folder).in1 == around.end();
}
}

struct FolderWatcher::State
{
    const int queue = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    const int wake_up = ::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    std::mutex mutex;
    std::vector<WatchPtr> watches;
    std::map<int, std::vector<Place>> places;
    bool is_stopped = false;

    ~State()
    {
        ::close(queue);
        ::close(wake_up);
    }

    void wake() const
    {
        ::eventfd_write(wake_up, 1);
    }

    bool add(const WatchPtr & watch, const fs::path & folder)
    {
        const std::lock_guard lock(mutex);
        if (watch->is_ended)
            return false;
        const int number = ::inotify_add_watch(queue, folder.c_str(), CHANGES | IN_ONLYDIR | IN_DONT_FOLLOW);
        if (number < 0)
            return errno == ENOENT || errno == ENOTDIR || errno == EACCES;
        std::vector<Place> & there = places[number];
        std::erase_if(there, [&](const Place & place) { return place.watch == watch; });
        there.push_back({watch, folder});
        return true;
    }

    /// Hidden folders are never shown, so they are left out. False when Linux allows no more watches.
    bool addAll(const WatchPtr & watch, const fs::path & folder)
    {
        std::vector<fs::path> waiting{folder};
        while (!waiting.empty())
        {
            const fs::path next = std::move(waiting.back());
            waiting.pop_back();
            if (!add(watch, next))
                return false;
            std::error_code error;
            if (watch->options.with_subfolders)
                for (fs::directory_iterator it(next, error), end; !error && it != end; it.increment(error))
                    if (std::error_code ignored; !it->path().filename().native().starts_with('.') &&
                        it->symlink_status(ignored).type() == fs::file_type::directory)
                        waiting.push_back(it->path());
        }
        return true;
    }

    void removeInside(const Watch & watch, const fs::path & folder)
    {
        const std::lock_guard lock(mutex);
        for (auto it = places.begin(); it != places.end();)
        {
            std::erase_if(it->second, [&](const Place & place) {
                return place.watch.get() == &watch && isInside(folder, place.folder);
            });
            if (it->second.empty())
            {
                ::inotify_rm_watch(queue, it->first);
                it = places.erase(it);
            }
            else
                ++it;
        }
    }

    WatchPtr open(const fs::path & folder, WatchOptions options, std::function<void(FolderChanges)> on_change)
    {
        const auto watch = std::make_shared<Watch>(folder.has_filename() ? folder : folder.parent_path(), options, std::move(on_change));
        {
            const std::lock_guard lock(mutex);
            if (is_stopped || queue < 0 || wake_up < 0)
                return nullptr;
            watches.push_back(watch);
        }
        std::error_code error;
        if (fs::is_directory(folder, error) && addAll(watch, watch->folder))
            return watch;
        end(*watch);
        return nullptr;
    }

    void end(Watch & watch)
    {
        {
            const std::lock_guard lock(mutex);
            watch.is_ended = true;
        }
        wake();
    }

    void removeEnded()
    {
        std::vector<WatchPtr> ended;
        {
            const std::lock_guard lock(mutex);
            const auto rest = std::ranges::stable_partition(watches, [](const WatchPtr & watch) { return !watch->is_ended; });
            ended.assign(rest.begin(), rest.end());
            watches.erase(rest.begin(), rest.end());
        }
        for (const WatchPtr & watch : ended)
            removeInside(*watch, watch->folder);
    }

    void takeOverflow()
    {
        std::vector<WatchPtr> all;
        {
            const std::lock_guard lock(mutex);
            all = watches;
            for (const WatchPtr & watch : all)
                watch->loseTrack();
        }
        for (const WatchPtr & watch : all)
            addAll(watch, watch->folder);
    }

    void take(const inotify_event & event)
    {
        if (event.mask & IN_Q_OVERFLOW)
            return takeOverflow();
        const std::string_view name = event.len > 0 ? event.name : "";
        std::vector<Place> moved, added;
        {
            const std::lock_guard lock(mutex);
            const auto found = places.find(event.wd);
            if (found == places.end())
                return;
            for (const Place & place : found->second)
            {
                Watch & watch = *place.watch;
                if (event.mask & (IN_DELETE_SELF | IN_MOVE_SELF | IN_UNMOUNT))
                {
                    if (place.folder == watch.folder)
                        watch.loseTrack();
                    continue;
                }
                const bool is_folder = event.mask & IN_ISDIR;
                if (name.empty() || (!is_folder && !watch.options.files))
                    continue;
                const fs::path path = place.folder / name;
                if (is_folder && watch.options.with_subfolders && !name.starts_with('.'))
                    (event.mask & (IN_CREATE | IN_MOVED_TO) ? added : moved).push_back({place.watch, path});
                std::set<fs::path> & changed = is_folder ? watch.folders : watch.files;
                if (changed.size() < MOST_CHANGES)
                    changed.insert(path);
                else
                    watch.lost_track = true;
                watch.note();
            }
            if (event.mask & IN_IGNORED)
                places.erase(found);
        }
        for (const Place & place : moved)
            removeInside(*place.watch, place.folder);
        for (const Place & place : added)
            if (!addAll(place.watch, place.folder))
            {
                const std::lock_guard lock(mutex);
                place.watch->loseTrack();
            }
    }

    void read()
    {
        alignas(inotify_event) std::array<char, 64 << 10> buffer;
        for (ssize_t size; (size = ::read(queue, buffer.data(), buffer.size())) > 0;)
            for (const char * at = buffer.data(); at < buffer.data() + size;)
            {
                const auto & event = *reinterpret_cast<const inotify_event *>(at);
                take(event);
                at += sizeof(inotify_event) + event.len;
            }
    }

    int waitTime()
    {
        const std::lock_guard lock(mutex);
        int wait = -1;
        for (const WatchPtr & watch : watches)
            if (watch->first)
            {
                const auto left = std::chrono::ceil<std::chrono::milliseconds>(watch->due() - Clock::now()).count();
                wait = wait < 0 ? int(std::max<int64_t>(0, left)) : std::min(wait, int(std::max<int64_t>(0, left)));
            }
        return wait;
    }

    void tell()
    {
        std::vector<std::pair<WatchPtr, FolderChanges>> due;
        {
            const std::lock_guard lock(mutex);
            for (const WatchPtr & watch : watches)
                if (watch->first && !watch->is_ended && watch->due() <= Clock::now())
                    due.emplace_back(watch, watch->takeChanges());
        }
        for (auto & [watch, changes] : due)
            watch->on_change(std::move(changes));
    }

    void run()
    {
        for (;;)
        {
            std::array<pollfd, 2> sources{{{queue, POLLIN, 0}, {wake_up, POLLIN, 0}}};
            if (::poll(sources.data(), sources.size(), waitTime()) < 0 && errno != EINTR)
                return;
            eventfd_t ignored;
            ::eventfd_read(wake_up, &ignored);
            {
                const std::lock_guard lock(mutex);
                if (is_stopped)
                {
                    watches.clear();
                    places.clear();
                    return;
                }
            }
            removeEnded();
            read();
            tell();
        }
    }
};

FolderWatcher::FolderWatcher() :
    m_state(std::make_shared<State>())
{
    std::thread([state = m_state] { state->run(); }).detach();
}

FolderWatcher::~FolderWatcher()
{
    {
        const std::lock_guard lock(m_state->mutex);
        m_state->is_stopped = true;
    }
    m_state->wake();
}

WatchFolder FolderWatcher::function() const
{
    return [state = m_state](const fs::path & folder, WatchOptions options,
        std::function<void(FolderChanges)> on_change) -> std::shared_ptr<void> {
#ifdef __ANDROID__
        if (picked::isPicked(folder))
            return android::onReturn([on_change = std::move(on_change)] { on_change({.lost_track = true}); });
#endif
#ifdef __ANDROID__
        // Not every change by another app or over the cable is announced. A whole tree would take too long each time.
        const std::shared_ptr<void> returns = !options.files || options.with_subfolders ? nullptr :
            android::onReturn([on_change] { on_change({.lost_track = true}); });
#else
        const std::shared_ptr<void> returns;
#endif
        const WatchPtr watch = state->open(folder, options, std::move(on_change));
        if (!watch)
            return returns;
        return {watch.get(), [state, watch, returns](void *) { state->end(*watch); }};
    };
}
}
