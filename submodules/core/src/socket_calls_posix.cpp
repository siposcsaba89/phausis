#include <socket_calls.h>

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <fstream>
#include <ifaddrs.h>
#include <net/if.h>
#include <poll.h>
#include <sstream>
#include <unistd.h>

namespace core::net
{
namespace calls
{
namespace
{
const size_t MOST_BYTES = 1 << 20;

template <typename Function>
int again(Function function)
{
    for (;;)
        if (const auto result = function(); result >= 0 || errno != EINTR)
            return int(result);
}
}

bool start()
{
    return true;
}

void close(SystemSocket socket)
{
    ::close(socket);
}

void shutDown(SystemSocket socket)
{
    ::shutdown(socket, SHUT_RDWR);
}

void setWaiting(SystemSocket socket, bool is_waiting)
{
    const int flags = ::fcntl(socket, F_GETFL);
    ::fcntl(socket, F_SETFL, is_waiting ? flags & ~O_NONBLOCK : flags | O_NONBLOCK);
}

bool isStillConnecting()
{
    return errno == EINPROGRESS || errno == EINTR;
}

int send(SystemSocket socket, std::string_view data)
{
    return again([&] { return ::send(socket, data.data(), std::min(data.size(), MOST_BYTES), MSG_NOSIGNAL); });
}

int receive(SystemSocket socket, std::span<char> data)
{
    return again([&] { return ::recv(socket, data.data(), std::min(data.size(), MOST_BYTES), 0); });
}

int receiveFrom(SystemSocket socket, std::span<char> data, sockaddr_in & from)
{
    AddressSize size = sizeof(from);
    return again([&] {
        return ::recvfrom(socket, data.data(), std::min(data.size(), MOST_BYTES), MSG_DONTWAIT, reinterpret_cast<sockaddr *>(&from), &size);
    });
}

int waitFor(std::span<const Watched> sockets, std::optional<std::chrono::microseconds> time)
{
    std::vector<pollfd> waiting;
    for (const Watched & one : sockets.first(std::min(sockets.size(), MOST_WAITED_FOR)))
        waiting.push_back({one.socket, short(one.is_for_writing ? POLLOUT : POLLIN), 0});
    const int left = time ? int(std::chrono::ceil<std::chrono::milliseconds>(std::max(*time, std::chrono::microseconds(0))).count()) : -1;
    return again([&] { return ::poll(waiting.data(), nfds_t(waiting.size()), left); });
}
}

std::vector<Address> localAddresses()
{
    std::vector<Address> addresses;
    ifaddrs * first = nullptr;
    if (::getifaddrs(&first) != 0)
        return addresses;
    for (const ifaddrs * one = first; one; one = one->ifa_next)
    {
        const bool is_network = (one->ifa_flags & IFF_UP) && (one->ifa_flags & IFF_MULTICAST) && !(one->ifa_flags & IFF_LOOPBACK);
        if (is_network && one->ifa_addr && one->ifa_addr->sa_family == AF_INET)
            addresses.push_back(calls::fromSystem(*reinterpret_cast<const sockaddr_in *>(one->ifa_addr)));
    }
    ::freeifaddrs(first);
    return addresses;
}

std::vector<Address> neighbours()
{
    const unsigned HAS_ANSWERED = 2;
    std::vector<Address> addresses;
    std::ifstream table("/proc/net/arp");
    std::string line;
    std::getline(table, line);
    while (std::getline(table, line))
    {
        std::istringstream fields(line);
        std::string host, type;
        unsigned flags = 0;
        fields >> host >> type >> std::hex >> flags;
        if (const auto address = Address::parse(host, 0); address && flags & HAS_ANSWERED)
            addresses.push_back(*address);
    }
    return addresses;
}

std::string computerName()
{
    std::ifstream file("/etc/machine-id");
    std::string id;
    file >> id;
    return id;
}
}
