#include "system/folders.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <mutex>
#include <set>
#include <thread>
#include <windows.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <ioevent.h>

namespace fs = std::filesystem;

namespace desktop::system
{
namespace
{
using Clock = std::chrono::steady_clock;

constexpr std::chrono::milliseconds QUIET{400};
constexpr std::chrono::milliseconds LONGEST{2000};
constexpr size_t MOST_CHANGES = 20'000;
constexpr size_t BUFFER_SIZE = 64 << 10; /// the most a drive on another computer accepts
constexpr DWORD FILES = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE;
constexpr DWORD FOLDERS = FILE_NOTIFY_CHANGE_DIR_NAME;

/// One kind of changes. Folders have their own, because a change does not tell which kind of file it is about.
struct Stream
{
    OVERLAPPED overlapped{};
    HANDLE handle = INVALID_HANDLE_VALUE;
    DWORD filter = 0;
    bool is_reading = false;
    std::vector<DWORD> buffer;
};

struct Watch
{
    fs::path folder;
    bool with_subfolders = false;
    std::function<void(FolderChanges)> on_change;
    std::array<Stream, 2> streams;
    HCMNOTIFICATION removal = nullptr;
    std::mutex * mutex = nullptr;
    bool is_ending = false;

    std::set<fs::path> files;
    std::set<fs::path> folders;
    bool lost_track = false;
    std::optional<Clock::time_point> first;
    Clock::time_point last;

    bool read(Stream & stream)
    {
        stream.is_reading = stream.handle != INVALID_HANDLE_VALUE && ReadDirectoryChangesW(stream.handle,
            stream.buffer.data(), DWORD(stream.buffer.size() * sizeof(DWORD)), with_subfolders, stream.filter, nullptr,
            &stream.overlapped, nullptr);
        return stream.is_reading;
    }
    void close()
    {
        for (Stream & stream : streams)
            if (const HANDLE handle = std::exchange(stream.handle, INVALID_HANDLE_VALUE); handle != INVALID_HANDLE_VALUE)
            {
                CancelIoEx(handle, nullptr);
                CloseHandle(handle);
            }
    }
    bool isReading() const
    {
        return std::ranges::any_of(streams, &Stream::is_reading);
    }
    void note()
    {
        last = Clock::now();
        if (!first)
            first = last;
    }
    Clock::time_point due() const
    {
        return std::min(last + QUIET, *first + LONGEST);
    }
    void take(const Stream & stream, DWORD bytes)
    {
        std::set<fs::path> & changed = stream.filter == FOLDERS ? folders : files;
        const auto * data = reinterpret_cast<const std::byte *>(stream.buffer.data());
        lost_track |= bytes == 0 || changed.size() > MOST_CHANGES;
        while (!lost_track)
        {
            const auto & change = *reinterpret_cast<const FILE_NOTIFY_INFORMATION *>(data);
            changed.insert(folder / std::wstring_view(change.FileName, change.FileNameLength / sizeof(wchar_t)));
            if (change.NextEntryOffset == 0)
                break;
            data += change.NextEntryOffset;
        }
        note();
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

/// Without this, "safely remove" would say that the drive is in use.
DWORD CALLBACK onDevice(HCMNOTIFICATION, PVOID context, CM_NOTIFY_ACTION action, PCM_NOTIFY_EVENT_DATA event, DWORD)
{
    Watch & watch = *static_cast<Watch *>(context);
    if (action == CM_NOTIFY_ACTION_DEVICEQUERYREMOVE || (action == CM_NOTIFY_ACTION_DEVICECUSTOMEVENT &&
        IsEqualGUID(event->u.DeviceHandle.EventGuid, GUID_IO_VOLUME_LOCK)))
    {
        const std::lock_guard lock(*watch.mutex);
        watch.close();
    }
    return ERROR_SUCCESS;
}
}

struct FolderWatcher::State
{
    HANDLE port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 1);
    std::mutex mutex;
    std::vector<std::unique_ptr<Watch>> watches;
    bool is_stopped = false;

    ~State()
    {
        CloseHandle(port);
    }

    Watch * open(const fs::path & folder, WatchOptions options, std::function<void(FolderChanges)> on_change)
    {
        auto watch = std::make_unique<Watch>();
        watch->folder = folder;
        watch->with_subfolders = options.with_subfolders;
        watch->on_change = std::move(on_change);
        watch->mutex = &mutex;
        watch->streams[0].filter = FOLDERS;
        watch->streams[1].filter = options.files ? FILES : 0;
        for (Stream & stream : watch->streams)
        {
            if (stream.filter == 0)
                continue;
            stream.buffer.resize(BUFFER_SIZE / sizeof(DWORD));
            stream.handle = CreateFileW(folder.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE |
                FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
            if (stream.handle == INVALID_HANDLE_VALUE ||
                !CreateIoCompletionPort(stream.handle, port, ULONG_PTR(watch.get()), 0))
            {
                watch->close();
                return nullptr;
            }
        }
        CM_NOTIFY_FILTER filter{.cbSize = sizeof(filter), .FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEHANDLE};
        filter.u.DeviceHandle.hTarget = watch->streams[0].handle;
        CM_Register_Notification(&filter, watch.get(), onDevice, &watch->removal);

        std::unique_lock lock(mutex);
        if (is_stopped)
        {
            lock.unlock();
            CM_Unregister_Notification(watch->removal);
            watch->close();
            return nullptr;
        }
        Watch * result = watch.get();
        watches.push_back(std::move(watch));
        for (Stream & stream : result->streams)
            if (stream.filter != 0 && !result->read(stream))
                result->is_ending = true;
        if (!result->is_ending)
            return result;
        PostQueuedCompletionStatus(port, 0, ULONG_PTR(result), nullptr);
        return nullptr;
    }

    void end(Watch & watch)
    {
        {
            const std::lock_guard lock(mutex);
            if (!std::ranges::contains(watches, &watch, &std::unique_ptr<Watch>::get))
                return;
        }
        if (const HCMNOTIFICATION removal = std::exchange(watch.removal, nullptr))
            CM_Unregister_Notification(removal);
        const std::lock_guard lock(mutex);
        watch.is_ending = true;
        watch.close();
        removeEnded(watch);
    }

    /// Windows writes into the buffers until the last read has ended.
    void removeEnded(const Watch & watch)
    {
        if (watch.is_ending && !watch.isReading() && !watch.removal)
            std::erase_if(watches, [&](const auto & other) { return other.get() == &watch; });
    }

    void finishRead(Watch & watch, OVERLAPPED * overlapped, bool is_good, DWORD bytes)
    {
        const std::lock_guard lock(mutex);
        Stream & stream = *std::ranges::find(watch.streams, overlapped, [](Stream & other) { return &other.overlapped; });
        stream.is_reading = false;
        if (watch.is_ending)
            return removeEnded(watch);
        if (stream.handle == INVALID_HANDLE_VALUE)
            return;
        if (is_good)
            watch.take(stream, bytes);
        if (!is_good || !watch.read(stream))
        {
            watch.close();
            watch.lost_track = true;
            watch.note();
        }
    }

    DWORD waitTime()
    {
        const std::lock_guard lock(mutex);
        DWORD wait = INFINITE;
        for (const auto & watch : watches)
            if (watch->first)
                wait = std::min(wait, DWORD(std::max<int64_t>(0,
                    std::chrono::ceil<std::chrono::milliseconds>(watch->due() - Clock::now()).count())));
        return wait;
    }

    void tell()
    {
        std::vector<std::pair<std::function<void(FolderChanges)>, FolderChanges>> due;
        {
            const std::lock_guard lock(mutex);
            for (const auto & watch : watches)
                if (watch->first && watch->due() <= Clock::now())
                    due.emplace_back(watch->on_change, watch->takeChanges());
        }
        for (auto & [on_change, changes] : due)
            on_change(std::move(changes));
    }

    void stop()
    {
        std::vector<Watch *> all;
        {
            const std::lock_guard lock(mutex);
            is_stopped = true;
            for (const auto & watch : watches)
                all.push_back(watch.get());
        }
        for (Watch * watch : all)
            end(*watch);
    }

    void run()
    {
        for (;;)
        {
            DWORD bytes = 0;
            ULONG_PTR key = 0;
            OVERLAPPED * overlapped = nullptr;
            const bool is_good = GetQueuedCompletionStatus(port, &bytes, &key, &overlapped, waitTime());
            if (overlapped)
                finishRead(*reinterpret_cast<Watch *>(key), overlapped, is_good, bytes);
            else if (is_good && !key)
                stop();
            else if (is_good)
                end(*reinterpret_cast<Watch *>(key));
            if (is_stopped && watches.empty())
                return;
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
    PostQueuedCompletionStatus(m_state->port, 0, 0, nullptr);
}

WatchFolder FolderWatcher::function() const
{
    return [state = m_state](const fs::path & folder, WatchOptions options,
        std::function<void(FolderChanges)> on_change) -> std::shared_ptr<void> {
        Watch * watch = state->open(folder, options, std::move(on_change));
        if (!watch)
            return nullptr;
        return {watch, [state](void * ended) { PostQueuedCompletionStatus(state->port, 0, ULONG_PTR(ended), nullptr); }};
    };
}
}
