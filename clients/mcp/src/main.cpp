#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <exception>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#else
#include <csignal>
#include <fcntl.h>
#include <unistd.h>
#endif
#include <common/program.h>
#include <common/settings.h>
#include <common/start_log.h>
#include <core/file_system.h>
#include <log/crash.h>
#include <log/log.h>
#include <mcp/line_reader.h>
#include <mcp/server.h>
#include <render/gpu_renderer.h>

namespace
{
constexpr size_t MAX_WAITING = 64;

#ifdef _WIN32
int readInput(char * data, unsigned size) { return _read(0, data, size); }
int writeTo(int file, const char * data, unsigned size) { return _write(file, data, size); }

/// Returns the real output. Whatever a library prints from now on goes to the error output.
int takeOutput()
{
    const int output = _dup(1);
    std::FILE * file = nullptr;
    if (_dup2(2, 1) != 0)
        static_cast<void>(freopen_s(&file, "NUL", "w", stdout));
    _setmode(0, _O_BINARY);
    _setmode(output, _O_BINARY);
    return output;
}
#else
int readInput(char * data, unsigned size) { return int(::read(0, data, size)); }
int writeTo(int file, const char * data, unsigned size) { return int(::write(file, data, size)); }

int takeOutput()
{
    std::signal(SIGPIPE, SIG_IGN);
    const int output = ::dup(1);
    if (::dup2(2, 1) < 0)
        static_cast<void>(std::freopen("/dev/null", "w", stdout));
    return output;
}
#endif

class Output
{
public:
    void send(const std::string & message)
    {
        const std::string line = message + "\n";
        for (size_t start = 0; start < line.size() && !m_broken;)
        {
            const int count = writeTo(m_file, line.data() + start, unsigned(std::min<size_t>(line.size() - start, 1 << 16)));
            m_broken = count <= 0;
            start += size_t(std::max(count, 0));
        }
    }
    bool isBroken() const
    {
        return m_broken;
    }
private:
    int m_file = takeOutput();
    bool m_broken = false;
};

/// Everything that wakes the main thread. The reader waits while too many messages are in it.
class Inbox
{
public:
    void add(mcp::Line line)
    {
        std::unique_lock lock(m_mutex);
        m_taken.wait(lock, [this] { return m_lines.size() < MAX_WAITING; });
        m_lines.push_back(std::move(line));
        m_changed.notify_one();
    }
    void wake()
    {
        const std::lock_guard lock(m_mutex);
        m_woken = true;
        m_changed.notify_one();
    }
    void end()
    {
        const std::lock_guard lock(m_mutex);
        m_ended = true;
        m_changed.notify_one();
    }
    /// Empty after the end of the input.
    std::optional<std::deque<mcp::Line>> take(const std::optional<core::Time> & deadline)
    {
        std::unique_lock lock(m_mutex);
        const auto ready = [this] { return m_woken || m_ended || !m_lines.empty(); };
        if (deadline)
            m_changed.wait_until(lock, *deadline, ready);
        else
            m_changed.wait(lock, ready);
        m_woken = false;
        if (m_ended && m_lines.empty())
            return std::nullopt;
        m_taken.notify_one();
        return std::exchange(m_lines, {});
    }
private:
    std::mutex m_mutex;
    std::condition_variable m_changed, m_taken;
    std::deque<mcp::Line> m_lines;
    bool m_woken = false;
    bool m_ended = false;
};

void readLines(Inbox & inbox)
{
    mcp::LineReader reader;
    std::vector<char> data(1 << 16);
    for (int count; (count = readInput(data.data(), unsigned(data.size()))) > 0;)
        for (mcp::Line & line : reader.add({data.data(), size_t(count)}))
            inbox.add(std::move(line));
    for (mcp::Line & line : reader.finish())
        inbox.add(std::move(line));
    inbox.end();
}

model::Result<std::shared_ptr<core::Workspace>> openProgram(const std::shared_ptr<Inbox> & inbox,
    const std::shared_ptr<core::FileSystem> & files, const std::shared_ptr<core::GalleryHistory> & gallery)
{
    auto lock = common::DataLock::take();
    if (!lock)
        return std::unexpected(lock.error());
    const auto program = std::make_shared<common::Program>(std::move(*lock), files,
        std::make_shared<render::GpuRenderer>(common::openPhotoFiles(files),
            render::RendererOptions{.log = [](const std::string & note) { logging::info("{}", note); }}), [inbox] { inbox->wake(); }, gallery);
    return std::shared_ptr<core::Workspace>(program, &program->workspace());
}

int runServer(Output & output, const std::shared_ptr<Inbox> & inbox)
{
    const auto files = std::make_shared<core::DiskFileSystem>();
    mcp::Server server({
        .open = [inbox, files, gallery = std::make_shared<core::GalleryHistory>()] { return openProgram(inbox, files, gallery); },
        .settings = [files] { return common::readSettings(*files, common::defaultSettingsFile()); },
        .files = files,
        .send = [&output](const std::string & message) { output.send(message); }});
    while (!output.isBroken())
    {
        const auto lines = inbox->take(server.nextDeadline());
        if (!lines)
            break;
        for (const mcp::Line & line : *lines)
            line.too_long ? server.rejectLongMessage() : server.receive(line.text);
        server.runPending();
    }
    if (server.close())
        return 0;
    logging::error("Some edits could not be saved");
    return 1;
}
}

int main()
{
    if (const auto written = logging::writeCrashFile())
        return *written;
    int result = 1;
    Output output;
    common::startLog("mcp", true);
    const auto inbox = std::make_shared<Inbox>();
    std::thread([inbox] { readLines(*inbox); }).detach();
    try
    {
        result = runServer(output, inbox);
    }
    catch (const std::exception & e)
    {
        logging::error("{}", e.what());
    }
    logging::finish();
    std::fflush(stderr);
    // The reader can still wait for input, and a normal end would wait for it.
    std::_Exit(result);
}
