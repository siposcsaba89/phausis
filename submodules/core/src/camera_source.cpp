#include "core/camera.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <format>
#include <span>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include "core/file_system.h"
#include "text.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
using std::chrono::steady_clock;

const size_t BLOCK = 256 << 10;
const size_t LARGEST_THUMBNAIL = 4 << 20;
const int BUSY_TRIES = 10;
const std::chrono::milliseconds BUSY_PAUSE{200};
const std::chrono::milliseconds CANCEL_PAUSE{5};
/// A read that goes on sees the cancel by itself. Only one that hangs needs the call to the camera.
const std::chrono::milliseconds BEFORE_DEVICE_CANCEL{300};

enum Status : DeviceStatus
{
    ACCESS_DENIED = 0x80070005,
    BUSY = 0x800700AA,
    NO_SUCH_DEVICE = 0x800701B1,
    ABORTED = 0x800703E3,
    NOT_CONNECTED = 0x8007048F,
    CANCELLED = 0x800704C7,
    DEVICE_NOT_OPEN = 0x802A0002
};

const std::array<DeviceStatus, 3> GONE = {NO_SUCH_DEVICE, NOT_CONNECTED, DEVICE_NOT_OPEN};

bool isFailure(DeviceStatus status)
{
    return hasFailed(status) && status != BUSY;
}

std::unexpected<model::Error> error(model::ErrorCode code, std::string message)
{
    return std::unexpected(model::Error{code, std::move(message)});
}

/// A camera could give a name that leads to another folder.
fs::path safeName(std::string name)
{
    for (char & c : name)
        if (static_cast<unsigned char>(c) < 0x20 || std::string_view("<>:\"/\\|?*").contains(c))
            c = '_';
    const size_t last = name.find_last_not_of(" .");
    name.resize(last == name.npos ? 0 : last + 1);
    if (name.empty() || !isUtf8(name))
        return "_";
    return std::u8string(name.begin(), name.end());
}

std::optional<int64_t> toFileTime(std::optional<std::chrono::local_seconds> time)
{
    if (!time)
        return std::nullopt;
    try
    {
        const auto system = std::chrono::current_zone()->to_sys(*time, std::chrono::choose::earliest);
        return std::chrono::duration_cast<fs::file_time_type::duration>(
            std::chrono::clock_cast<fs::file_time_type::clock>(system).time_since_epoch()).count();
    }
    catch (const std::runtime_error &) // no time zones on this computer
    {
        return std::nullopt;
    }
}

class CameraSource final : public ImportSource
{
public:
    CameraSource(std::shared_ptr<CameraDevice> device, std::string name, std::shared_ptr<model::PhotoSource> photos) :
        m_device(std::move(device)), m_name(std::move(name)), m_photos(std::move(photos))
    {
    }

    model::Result<std::vector<fs::path>> list(const std::function<bool(SourceFile)> & on_file) override
    {
        const Call call(*this);
        if (const auto opened = open(); !opened)
            return std::unexpected(opened.error());
        std::vector<fs::path> unread;
        std::vector<Folder> waiting = {{safeName(m_name), {}}};
        while (!waiting.empty())
        {
            const Folder folder = std::move(waiting.back());
            waiting.pop_back();
            const auto read = listFolder(folder, waiting, on_file);
            if (read)
                continue;
            // A camera without one readable card is not an empty camera.
            if (folder.id.empty() || m_cancelled || read.error().code == model::ErrorCode::Cancelled ||
                read.error().code == model::ErrorCode::Disconnected)
                return std::unexpected(read.error());
            unread.push_back(folder.path);
        }
        return unread;
    }

    model::Result<void> read(const SourceFile & file, const DataSink & sink) override
    {
        return readWith(&CameraDevice::openFile, file, sink);
    }

    model::Result<model::StoredThumbnail> readThumbnail(const SourceFile & file) override
    {
        if (!m_photos)
            return ImportSource::readThumbnail(file);
        std::string jpeg;
        const auto read = readWith(&CameraDevice::openThumbnail, file, [&](std::string_view data) -> model::Result<void> {
            jpeg += data;
            return jpeg.size() <= LARGEST_THUMBNAIL ? model::Result<void>() :
                error(model::ErrorCode::Unsupported, "the thumbnail is too large");
        });
        if (!read)
            return std::unexpected(read.error());
        return m_photos->decodeThumbnail(std::as_bytes(std::span(jpeg)));
    }

    void cancel() override
    {
        m_cancelled = true;
        const auto now = steady_clock::now().time_since_epoch().count();
        int64_t first = 0;
        if (!m_is_running || m_cancel_time.compare_exchange_strong(first, now) ||
            now - first < steady_clock::duration(BEFORE_DEVICE_CANCEL).count() || m_is_cancelling->exchange(true))
            return;
        std::thread([device = m_device, is_cancelling = m_is_cancelling] {
            device->cancel();
            *is_cancelling = false;
        }).detach();
    }
private:
    struct Folder
    {
        fs::path path;
        std::string id;
    };

    class Call
    {
    public:
        explicit Call(CameraSource & source) : m_source(source)
        {
            // The cancel of an earlier call must not end this one.
            while (*m_source.m_is_cancelling)
                std::this_thread::sleep_for(CANCEL_PAUSE);
            m_source.m_cancelled = false;
            m_source.m_cancel_time = 0;
            m_source.m_is_running = true;
        }
        ~Call()
        {
            m_source.m_is_running = false;
        }
        Call(const Call &) = delete;
        Call & operator=(const Call &) = delete;
    private:
        CameraSource & m_source;
    };

    model::Result<void> open()
    {
        if (m_is_gone)
            return disconnected();
        if (m_is_open)
            return {};
        const auto opened = ask([&] { return m_device->open(); });
        m_is_open = opened.has_value();
        return opened;
    }

    model::Result<void> listFolder(const Folder & folder, std::vector<Folder> & folders, const std::function<bool(SourceFile)> & on_file)
    {
        std::vector<std::string> ids;
        if (const auto listed = ask([&] { ids.clear(); return m_device->list(folder.id, ids); }); !listed)
            return listed;
        std::optional<model::Error> problem;
        for (const std::string & id : ids)
        {
            CameraObject object;
            if (const auto described = ask([&] { return m_device->describe(id, object); }); !described)
            {
                problem = described.error();
                if (m_is_gone || m_cancelled)
                    break;
                continue;
            }
            const fs::path path = folder.path / safeName(object.name);
            if (object.is_folder)
                folders.push_back({path, id});
            else if (!on_file({path, id, object.size, object.created ? object.created : object.modified,
                {toFileTime(object.created), toFileTime(object.modified)}}))
                return cancelled();
        }
        return problem ? model::Result<void>(std::unexpected(*problem)) : model::Result<void>();
    }

    model::Result<void> readWith(DeviceStatus (CameraDevice::*open_stream)(const std::string &), const SourceFile & file,
        const DataSink & sink)
    {
        const Call call(*this);
        if (const auto opened = open(); !opened)
            return opened;
        if (const auto started = ask([&] { return ((*m_device).*open_stream)(file.id); }); !started)
            return started;
        const auto read = readOpenFile(sink);
        m_device->closeFile();
        return read;
    }

    model::Result<void> readOpenFile(const DataSink & sink)
    {
        std::string block(BLOCK, '\0');
        for (;;)
        {
            size_t count = 0;
            if (const auto read = ask([&] { return m_device->read(block, count); }, 1); !read)
                return read;
            if (count == 0)
                return {};
            if (const auto taken = sink(std::string_view(block).substr(0, count)); !taken)
                return taken;
        }
    }

    /// Another program can use the camera for a moment, so a call that found it busy is made again.
    template <typename Function>
    model::Result<void> ask(Function function, int tries = BUSY_TRIES)
    {
        DeviceStatus status = 0;
        for (int i = 0; i < tries; ++i)
        {
            if (m_cancelled)
                return cancelled();
            status = function();
            if (status != BUSY)
                break;
            if (i + 1 < tries)
                std::this_thread::sleep_for(BUSY_PAUSE);
        }
        if (!hasFailed(status))
            return {};
        if (m_cancelled || status == ABORTED || status == CANCELLED)
            return cancelled();
        if (status == BUSY)
            return error(model::ErrorCode::Busy, m_name + " is busy, perhaps another program uses it");
        if (status == ACCESS_DENIED)
            return error(model::ErrorCode::AccessDenied, m_name + " does not allow it, perhaps another program uses it");
        // A pulled cable first looks like any other failure, but then nothing works any more.
        CameraObject root;
        if (!m_is_open || std::ranges::contains(GONE, status) || isFailure(m_device->describe({}, root)))
        {
            m_is_gone = true;
            return disconnected();
        }
        return error(model::ErrorCode::IoFailure, std::format("{} could not read it (system error {:08X})", m_name, status));
    }

    static std::unexpected<model::Error> cancelled()
    {
        return error(model::ErrorCode::Cancelled, "the reading was cancelled");
    }

    std::unexpected<model::Error> disconnected() const
    {
        return error(model::ErrorCode::Disconnected, m_name + " does not answer. It was perhaps switched off, or its cable was pulled "
            "out. Finished files stay, and a new import goes on");
    }

    std::shared_ptr<CameraDevice> m_device;
    std::string m_name;
    std::shared_ptr<model::PhotoSource> m_photos;
    bool m_is_open = false;
    bool m_is_gone = false;
    std::atomic<bool> m_cancelled = false;
    std::atomic<bool> m_is_running = false;
    std::atomic<int64_t> m_cancel_time = 0; /// of the first cancel of this call
    std::shared_ptr<std::atomic<bool>> m_is_cancelling = std::make_shared<std::atomic<bool>>(false);
};
}

std::shared_ptr<ImportSource> openCameraSource(std::shared_ptr<CameraDevice> device, std::string name, std::shared_ptr<model::PhotoSource> photos)
{
    // Closing the connection can hang, and the last owner can be the main thread.
    return {new CameraSource(std::move(device), std::move(name), std::move(photos)), [](CameraSource * source) {
        std::thread([source] { delete source; }).detach();
    }};
}
}
