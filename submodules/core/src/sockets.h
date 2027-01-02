#pragma once

#include <atomic>
#include <chrono>
#include <compare>
#include <cstdint>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// Connections over IPv4, the same on all systems. When something does not work, the answer is false or empty: there is nothing a caller
/// could do about the different reasons.
namespace core::net
{
struct Address
{
    uint32_t host = 0; /// its first number is in the highest bits. Zero stands for all networks of this computer
    uint16_t port = 0; /// zero lets the system choose one

    /// Such as 192.168.0.12
    static std::optional<Address> parse(const std::string & host, uint16_t port);
    std::string hostText() const;

    auto operator<=>(const Address &) const = default;
};

const Address THIS_COMPUTER{0x7F000001};

/// Of the networks this computer is in, without itself.
std::vector<Address> localAddresses();
/// Devices this computer has talked to. Empty on Android, which does not tell them.
std::vector<Address> neighbours();
/// Something that is the same every time and different on each computer. Empty when the system does not tell it, as on Android.
std::string computerName();

/// Closes itself.
class Socket
{
public:
    using Handle = intptr_t;
    static constexpr Handle NONE = -1;

    explicit Socket(Handle handle = NONE) : m_handle(handle) {}
    ~Socket() { close(); }
    Socket(Socket && other) noexcept;
    Socket & operator=(Socket && other) noexcept;

    void close();
    Handle handle() const { return m_handle; }
    explicit operator bool() const { return m_handle != NONE; }
private:
    Handle m_handle;
};

class TcpConnection
{
public:
    /// Ends the old one. Returns early when the value becomes true.
    bool open(const Address & to, const std::atomic<bool> & is_given_up);
    void take(Socket socket);
    void close();
    /// From any thread. It ends a call that waits.
    void shutDown();

    bool send(std::string_view data);
    /// Waits for at least one byte. Zero when the connection has ended.
    size_t receiveSome(std::span<char> data);
    /// All of it, or false.
    bool receive(std::span<char> data);
private:
    std::mutex m_mutex; /// for closing and shutting down
    Socket m_socket;
};

/// Takes connections from this computer only.
class TcpListener
{
public:
    TcpListener();

    Address address() const;
    /// Waits for the next one. False after close().
    bool accept(TcpConnection & connection);
    /// From any thread.
    void close() { m_is_closed = true; }
private:
    Socket m_socket;
    std::atomic<bool> m_is_closed = false;
};

class UdpSocket
{
public:
    struct Message
    {
        Address from;
        size_t size = 0;
    };

    UdpSocket() = default;
    /// A shared port can be used by several programs at the same time.
    explicit UdpSocket(const Address & local, bool is_shared = false);

    explicit operator bool() const { return bool(m_socket); }
    Address address() const;
    /// Messages to a group go out to this network.
    void sendGroupsTo(const Address & local);
    /// Gets what is sent to the group on this network.
    void join(const Address & group, const Address & local);
    void send(std::string_view data, const Address & to);
    /// Does not wait. Empty when nothing is there.
    std::optional<Message> receive(std::span<char> data);
private:
    friend bool waitFor(std::span<const UdpSocket * const>, std::optional<std::chrono::microseconds>);

    Socket m_socket;
};

/// So many of the sockets, the first ones, can be waited for at once.
const size_t MOST_WAITED_FOR = 64;
/// True when one of them has a message, false when the time is over or it is not possible. Without a time it waits for ever.
bool waitFor(std::span<const UdpSocket * const> sockets, std::optional<std::chrono::microseconds> time);
}
