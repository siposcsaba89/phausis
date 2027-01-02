#include "import_places_linux.h"

#include <csignal>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>
#include <fstream>
#include <functional>
#include <linux/netlink.h>
#include <memory>
#include <network_camera.h>
#include <optional>
#include <poll.h>
#include <set>
#include <sockets.h>
#include <spawn.h>
#include <sstream>
#include <string>
#include <string_view>
#include <fcntl.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <system_error>
#include <thread>
#include <unistd.h>
#include <utility>
#include "core/file_system.h"
#include "import_place_names.h"
#include <model/append.h>

namespace fs = std::filesystem;

namespace core
{
namespace
{
const char * const MOUNTS = "/proc/self/mountinfo";
const unsigned KERNEL_EVENTS = 1;
const int LOOKS_AFTER_CHANGE = 6;
const int LOOK_AGAIN_MS = 1000;

/// The given number of digits follow the mark: \040 in the list of mounts, %20 in the names of gvfs.
std::string decoded(std::string_view text, char mark, size_t digits, int base)
{
    std::string result;
    for (size_t i = 0; i < text.size(); ++i)
    {
        const std::string code(text.substr(i + 1, digits));
        char * end = nullptr;
        const long value = std::strtol(code.c_str(), &end, base);
        const bool is_code = text[i] == mark && code.size() == digits && end == code.c_str() + digits;
        result += is_code ? char(value) : text[i];
        i += is_code ? digits : 0;
    }
    return result;
}

std::string firstWord(const fs::path & file)
{
    std::ifstream stream(file);
    std::string word;
    stream >> word;
    return word;
}

/// Built-in readers do not call their cards removable, but they tell them from the memory that is soldered in.
bool isCard(const fs::path & device)
{
    std::error_code error;
    const fs::path real = fs::canonical(device, error);
    if (error)
        return false;
    const fs::path drive = fs::exists(real / "partition", error) ? real.parent_path() : real;
    return firstWord(drive / "removable") == "1" || firstWord(drive / "device" / "type") == "SD";
}

bool hasPhotos(const fs::path & folder)
{
    std::error_code error;
    return fs::is_directory(folder / "DCIM", error);
}

std::optional<fs::path> folderWithPhotos(const fs::path & camera)
{
    if (hasPhotos(camera))
        return camera;
    std::error_code error;
    for (fs::directory_iterator it(camera, error), end; !error && it != end; it.increment(error))
        if (hasPhotos(it->path()))
            return it->path();
    return std::nullopt;
}

fs::path desktopMounts()
{
    const char * runtime = std::getenv("XDG_RUNTIME_DIR");
    return runtime ? fs::path(runtime) / "gvfs" : fs::path();
}

/// KDE opens a camera only when somebody clicks on it. This does nothing when the desktop has no gvfs. Ends early when
/// stop can be read.
bool openInDesktop(const fs::path & device, int stop)
{
    const char * const command[] = {"timeout", "20", "gio", "mount", "-d", device.c_str(), nullptr};
    posix_spawn_file_actions_t files;
    ::posix_spawn_file_actions_init(&files);
    ::posix_spawn_file_actions_addopen(&files, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    ::posix_spawn_file_actions_addopen(&files, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    ::posix_spawn_file_actions_adddup2(&files, STDOUT_FILENO, STDERR_FILENO);
    pid_t process = 0;
    const int error = ::posix_spawnp(&process, command[0], &files, nullptr, const_cast<char * const *>(command), environ);
    ::posix_spawn_file_actions_destroy(&files);
    int status = 0;
    if (error != 0)
        return false;
    pollfd stopped{stop, POLLIN, 0};
    pid_t ended = 0;
    while ((ended = ::waitpid(process, &status, WNOHANG)) == 0)
        if (::poll(&stopped, 1, 50) > 0)
        {
            ::kill(process, SIGTERM);
            ::waitpid(process, &status, 0);
            return false;
        }
    if (ended < 0)
        return false;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

class Watch
{
public:
    explicit Watch(std::function<void()> changed) : m_changed(std::move(changed))
    {
        sockaddr_nl address{};
        address.nl_family = AF_NETLINK;
        address.nl_groups = KERNEL_EVENTS;
        if (::bind(m_events, reinterpret_cast<const sockaddr *>(&address), sizeof(address)) != 0)
        {
            ::close(m_events);
            m_events = -1;
        }
        m_thread = std::thread([this] { run(); });
    }
    /// Waits for a call that runs.
    ~Watch()
    {
        ::eventfd_write(m_stop, 1);
        m_thread.join();
        for (const int handle : {m_mounts, m_events, m_stop})
            if (handle >= 0)
                ::close(handle);
    }
    Watch(const Watch &) = delete;
    Watch & operator=(const Watch &) = delete;
private:
    void run()
    {
        std::array<pollfd, 3> waiting{{{m_stop, POLLIN, 0}, {m_mounts, POLLPRI, 0}, {m_events, POLLIN, 0}}};
        while (true)
        {
            const int found = ::poll(waiting.data(), waiting.size(), m_looks > 0 ? LOOK_AGAIN_MS : -1);
            if (found < 0)
            {
                if (errno == EINTR)
                    continue;
                return;
            }
            if (waiting[0].revents)
                return;
            const bool has_usb = waiting[2].revents && readEvents();
            if (has_usb)
                m_looks = LOOKS_AFTER_CHANGE;
            if (waiting[1].revents || has_usb || (found == 0 && hasOtherCameras()))
                m_changed();
        }
    }

    /// The desktop needs some seconds until it knows a new camera, and gives no notice when it shows it as a folder.
    bool hasOtherCameras()
    {
        --m_looks;
        const std::set<fs::path> connected = camerasOnUsb("/sys");
        std::erase_if(m_opened, [&](const fs::path & device) { return !connected.contains(device); });
        for (const fs::path & device : connected)
            if (!m_opened.contains(device) && openInDesktop(device, m_stop))
                m_opened.insert(device);
        std::vector<fs::path> folders;
        for (const ImportPlace & camera : camerasAmong(desktopMounts()))
            folders.push_back(camera.folder);
        return std::exchange(m_folders, folders) != folders;
    }

    bool readEvents() const
    {
        std::array<char, 8192> text;
        bool has_usb = false;
        for (ssize_t size; (size = ::recv(m_events, text.data(), text.size(), 0)) > 0;)
            has_usb |= std::string_view(text.data(), size_t(size)).contains("DEVTYPE=usb_device");
        return has_usb;
    }

    std::function<void()> m_changed;
    int m_looks = LOOKS_AFTER_CHANGE;
    std::set<fs::path> m_opened;
    std::vector<fs::path> m_folders;
    int m_stop = ::eventfd(0, EFD_CLOEXEC);
    int m_mounts = ::open(MOUNTS, O_RDONLY | O_CLOEXEC);
    int m_events = ::socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_KOBJECT_UEVENT);
    std::thread m_thread;
};

class LinuxPlaces final : public ImportPlaces
{
public:
    model::Result<std::vector<ImportPlace>> list() override
    {
        std::vector<ImportPlace> places = camerasAmong(desktopMounts());
        std::ifstream mounts(MOUNTS);
        model::append(places, cardsAmong(mounts, "/sys"));
        makeNamesDifferent(places);
        return places;
    }

    std::shared_ptr<void> watch(std::function<void()> changed) override
    {
        return std::make_shared<Watch>(std::move(changed));
    }

    /// The desktop has opened it already, so every place has a folder.
    std::shared_ptr<CameraDevice> open(const ImportPlace &) override
    {
        return nullptr;
    }
};
}

std::vector<ImportPlace> cardsAmong(std::istream & mounts, const fs::path & system)
{
    std::vector<ImportPlace> cards;
    std::set<std::string> known;
    for (std::string line; std::getline(mounts, line);)
    {
        std::istringstream fields(line);
        std::string id, parent, device, root, place;
        if (!(fields >> id >> parent >> device >> root >> place) || root != "/" || known.contains(device) ||
            !isCard(system / "dev" / "block" / device))
            continue;
        const fs::path folder = decoded(place, '\\', 3, 8);
        if (!hasPhotos(folder))
            continue;
        known.insert(device);
        cards.push_back({toUtf8(folder.has_filename() ? folder.filename() : folder), {}, folder});
    }
    return cards;
}

std::vector<ImportPlace> camerasAmong(const fs::path & desktop_mounts)
{
    std::vector<ImportPlace> cameras;
    std::error_code error;
    for (fs::directory_iterator it(desktop_mounts, error), end; !error && it != end; it.increment(error))
    {
        std::string name = it->path().filename().native();
        const size_t start = name.find(":host=");
        if (start == name.npos || !(name.starts_with("gphoto2:") || name.starts_with("mtp:")))
            continue;
        name = decoded(std::string_view(name).substr(start + std::string_view(":host=").size()), '%', 2, 16);
        std::ranges::replace(name, '_', ' ');
        if (const auto folder = folderWithPhotos(it->path()))
            cameras.push_back({toUtf8(fs::path(name)), {}, *folder});
    }
    std::ranges::sort(cameras, {}, &ImportPlace::name);
    return cameras;
}

std::set<fs::path> camerasOnUsb(const fs::path & system)
{
    const std::string STILL_IMAGE = "06";
    std::set<fs::path> cameras;
    std::error_code error;
    for (fs::directory_iterator it(system / "bus" / "usb" / "devices", error), end; !error && it != end; it.increment(error))
    {
        const std::string name = it->path().filename().native();
        const size_t colon = name.find(':');
        if (colon == name.npos || firstWord(it->path() / "bInterfaceClass") != STILL_IMAGE)
            continue;
        const fs::path device = it->path().parent_path() / name.substr(0, colon);
        const std::string bus = firstWord(device / "busnum"), number = firstWord(device / "devnum");
        if (!bus.empty() && !number.empty())
            cameras.insert(std::format("/dev/bus/usb/{:0>3}/{:0>3}", bus, number));
    }
    return cameras;
}

std::shared_ptr<ImportPlaces> systemImportPlaces()
{
    return withNetworkCameras(std::make_shared<LinuxPlaces>(), net::computerName());
}
}
