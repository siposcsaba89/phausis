#include <system/web_page.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <optional>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <model/program_name.h>

namespace desktop::system
{
namespace
{
using Clock = std::chrono::steady_clock;

class File
{
public:
    explicit File(int number) : m_number(number) {}
    ~File() { close(); }
    File(const File &) = delete;
    File & operator=(const File &) = delete;

    int number() const { return m_number; }
    void close()
    {
        if (m_number >= 0)
            ::close(m_number);
        m_number = -1;
    }
private:
    int m_number;
};

model::Error failed(const std::string & reason)
{
    return {model::ErrorCode::IoFailure, reason};
}

int startCurl(const std::string & address, int output, pid_t & process)
{
    const std::string most_seconds = std::to_string(WEB_PAGE_SECONDS), most_bytes = std::to_string(LONGEST_WEB_PAGE);
    const char * const arguments[] = {"curl", "--disable", "--silent", "--fail", "--globoff", "--proto", "=https", "--proto-redir", "=https",
        "--location", "--max-redirs", "5", "--connect-timeout", "5", "--max-time", most_seconds.c_str(), "--max-filesize", most_bytes.c_str(),
        "--user-agent", model::PROGRAM_NAME, "--url", address.c_str(), nullptr};
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&actions, output, STDOUT_FILENO);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    const int error = posix_spawnp(&process, "curl", &actions, nullptr, const_cast<char * const *>(arguments), environ);
    posix_spawn_file_actions_destroy(&actions);
    return error;
}

std::optional<std::string> readAll(int input)
{
    const Clock::time_point end = Clock::now() + std::chrono::seconds(WEB_PAGE_SECONDS + 2);
    std::string text;
    std::array<char, 4096> part;
    for (;;)
    {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now()).count();
        pollfd waiting{input, POLLIN, 0};
        const int ready = left > 0 ? poll(&waiting, 1, int(left)) : 0;
        if (ready < 0 && errno == EINTR)
            continue;
        if (ready <= 0)
            return std::nullopt;
        const ssize_t count = read(input, part.data(), part.size());
        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0 || text.size() + size_t(std::max<ssize_t>(count, 0)) > LONGEST_WEB_PAGE)
            return std::nullopt;
        if (count == 0)
            return text;
        text.append(part.data(), size_t(count));
    }
}
}

model::Result<std::string> readWebPage(const std::string & address)
{
    int ends[2];
    if (pipe2(ends, O_CLOEXEC) != 0)
        return std::unexpected(failed("no pipe could be made"));
    const File input(ends[0]);
    File output(ends[1]);
    pid_t process = 0;
    if (const int error = startCurl(address, output.number(), process); error != 0)
        return std::unexpected(error == ENOENT ? model::Error{model::ErrorCode::Unsupported, "the program curl is not installed"} :
            failed("curl was not started, error " + std::to_string(error)));
    output.close();
    std::optional<std::string> text = readAll(input.number());
    if (!text)
        kill(process, SIGKILL);
    int status = 0;
    while (waitpid(process, &status, 0) < 0)
        if (errno != EINTR)
            return std::unexpected(failed("curl has ended in an unknown way"));
    if (!text)
        return std::unexpected(failed("the answer took too long or was too long"));
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        return std::unexpected(failed("curl has ended with " + std::to_string(WIFEXITED(status) ? WEXITSTATUS(status) : -1)));
    return std::move(*text);
}
}
