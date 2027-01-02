#include <socket_calls.h>

#include <algorithm>
#include <array>
#include <utility>

namespace core::net
{
namespace
{
const std::chrono::milliseconds CANCEL_LOOK{100};

calls::SystemSocket of(const Socket & socket)
{
    return calls::SystemSocket(socket.handle());
}

Socket create(int type, int protocol)
{
    return Socket(calls::start() ? Socket::Handle(::socket(AF_INET, type, protocol)) : Socket::NONE);
}

template <typename Value>
void setOption(const Socket & socket, int level, int option, const Value & value)
{
    ::setsockopt(of(socket), level, option, reinterpret_cast<const char *>(&value), sizeof(value));
}

bool bindTo(const Socket & socket, const Address & local)
{
    const sockaddr_in address = calls::toSystem(local);
    return ::bind(of(socket), reinterpret_cast<const sockaddr *>(&address), sizeof(address)) == 0;
}

Address addressOf(const Socket & socket)
{
    sockaddr_in address{};
    calls::AddressSize size = sizeof(address);
    ::getsockname(of(socket), reinterpret_cast<sockaddr *>(&address), &size);
    return calls::fromSystem(address);
}

bool connect(const Socket & socket, const Address & to, const std::atomic<bool> & is_given_up)
{
    const sockaddr_in address = calls::toSystem(to);
    calls::setWaiting(of(socket), false);
    bool is_connected = ::connect(of(socket), reinterpret_cast<const sockaddr *>(&address), sizeof(address)) == 0;
    bool is_waiting = !is_connected && calls::isStillConnecting();
    while (is_waiting && !is_given_up)
    {
        const calls::Watched watched{of(socket), true};
        const int found = calls::waitFor({&watched, 1}, CANCEL_LOOK);
        is_waiting = found == 0;
        int error = 0;
        calls::AddressSize size = sizeof(error);
        is_connected = found > 0 && ::getsockopt(of(socket), SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&error), &size) == 0 && error == 0;
    }
    calls::setWaiting(of(socket), true);
    return is_connected;
}
}

std::optional<Address> Address::parse(const std::string & host, uint16_t port)
{
    in_addr address{};
    return ::inet_pton(AF_INET, host.c_str(), &address) == 1 ? std::optional(Address{ntohl(address.s_addr), port}) : std::nullopt;
}

std::string Address::hostText() const
{
    const sockaddr_in address = calls::toSystem(*this);
    std::array<char, INET_ADDRSTRLEN> text{};
    return ::inet_ntop(AF_INET, &address.sin_addr, text.data(), text.size()) ? text.data() : std::string();
}

Socket::Socket(Socket && other) noexcept : m_handle(std::exchange(other.m_handle, NONE)) {}

Socket & Socket::operator=(Socket && other) noexcept
{
    if (this != &other)
    {
        close();
        m_handle = std::exchange(other.m_handle, NONE);
    }
    return *this;
}

void Socket::close()
{
    if (m_handle != NONE)
        calls::close(calls::SystemSocket(std::exchange(m_handle, NONE)));
}

bool TcpConnection::open(const Address & to, const std::atomic<bool> & is_given_up)
{
    close();
    Socket created = create(SOCK_STREAM, IPPROTO_TCP);
    if (!created || !connect(created, to, is_given_up))
        return false;
    take(std::move(created));
    return true;
}

void TcpConnection::take(Socket socket)
{
    setOption(socket, IPPROTO_TCP, TCP_NODELAY, int(1));
    const std::lock_guard lock(m_mutex);
    m_socket = std::move(socket);
}

void TcpConnection::close()
{
    const std::lock_guard lock(m_mutex);
    m_socket.close();
}

void TcpConnection::shutDown()
{
    const std::lock_guard lock(m_mutex);
    if (m_socket)
        calls::shutDown(of(m_socket));
}

bool TcpConnection::send(std::string_view data)
{
    while (!data.empty())
    {
        const int sent = calls::send(of(m_socket), data);
        if (sent <= 0)
            return false;
        data.remove_prefix(size_t(sent));
    }
    return true;
}

size_t TcpConnection::receiveSome(std::span<char> data)
{
    return size_t(std::max(calls::receive(of(m_socket), data), 0));
}

bool TcpConnection::receive(std::span<char> data)
{
    while (!data.empty())
    {
        const size_t got = receiveSome(data);
        if (got == 0)
            return false;
        data = data.subspan(got);
    }
    return true;
}

TcpListener::TcpListener() : m_socket(create(SOCK_STREAM, IPPROTO_TCP))
{
    if (m_socket && (!bindTo(m_socket, THIS_COMPUTER) || ::listen(of(m_socket), SOMAXCONN) != 0))
        m_socket.close();
}

Address TcpListener::address() const
{
    return addressOf(m_socket);
}

bool TcpListener::accept(TcpConnection & connection)
{
    while (m_socket && !m_is_closed)
    {
        const calls::Watched watched{of(m_socket)};
        const int found = calls::waitFor({&watched, 1}, CANCEL_LOOK);
        if (found < 0)
            return false;
        if (found == 0)
            continue;
        Socket accepted(Socket::Handle(::accept(of(m_socket), nullptr, nullptr)));
        if (!accepted)
            return false;
        connection.take(std::move(accepted));
        return true;
    }
    return false;
}

UdpSocket::UdpSocket(const Address & local, bool is_shared) : m_socket(create(SOCK_DGRAM, IPPROTO_UDP))
{
    if (is_shared)
        setOption(m_socket, SOL_SOCKET, SO_REUSEADDR, int(1));
    if (m_socket && !bindTo(m_socket, local))
        m_socket.close();
}

Address UdpSocket::address() const
{
    return addressOf(m_socket);
}

void UdpSocket::sendGroupsTo(const Address & local)
{
    setOption(m_socket, IPPROTO_IP, IP_MULTICAST_IF, calls::toSystem(local).sin_addr);
}

void UdpSocket::join(const Address & group, const Address & local)
{
    setOption(m_socket, IPPROTO_IP, IP_ADD_MEMBERSHIP,
        ip_mreq{.imr_multiaddr = calls::toSystem(group).sin_addr, .imr_interface = calls::toSystem(local).sin_addr});
}

void UdpSocket::send(std::string_view data, const Address & to)
{
    const sockaddr_in address = calls::toSystem(to);
    ::sendto(of(m_socket), data.data(), int(data.size()), 0, reinterpret_cast<const sockaddr *>(&address), sizeof(address));
}

std::optional<UdpSocket::Message> UdpSocket::receive(std::span<char> data)
{
    const calls::Watched watched{of(m_socket)};
    if (!m_socket || calls::waitFor({&watched, 1}, std::chrono::microseconds(0)) <= 0)
        return std::nullopt;
    sockaddr_in from{};
    const int size = calls::receiveFrom(of(m_socket), data, from);
    return size < 0 ? std::nullopt : std::optional(Message{calls::fromSystem(from), size_t(size)});
}

bool waitFor(std::span<const UdpSocket * const> sockets, std::optional<std::chrono::microseconds> time)
{
    std::vector<calls::Watched> watched;
    for (const UdpSocket * socket : sockets.first(std::min(sockets.size(), MOST_WAITED_FOR)))
        watched.push_back({of(socket->m_socket)});
    return calls::waitFor(watched, time) > 0;
}
}
