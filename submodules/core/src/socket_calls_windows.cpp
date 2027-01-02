#include <socket_calls.h>

#include <Windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <algorithm>

namespace core::net
{
namespace calls
{
namespace
{
const size_t MOST_BYTES = 1 << 20;
static_assert(MOST_WAITED_FOR <= FD_SETSIZE);
}

bool start()
{
    static const bool started = [] {
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    return started;
}

void close(SystemSocket socket)
{
    closesocket(socket);
}

void shutDown(SystemSocket socket)
{
    shutdown(socket, SD_BOTH);
}

void setWaiting(SystemSocket socket, bool is_waiting)
{
    u_long no_waiting = is_waiting ? 0 : 1;
    ioctlsocket(socket, FIONBIO, &no_waiting);
}

bool isStillConnecting()
{
    return WSAGetLastError() == WSAEWOULDBLOCK;
}

int send(SystemSocket socket, std::string_view data)
{
    return ::send(socket, data.data(), int(std::min(data.size(), MOST_BYTES)), 0);
}

int receive(SystemSocket socket, std::span<char> data)
{
    return recv(socket, data.data(), int(std::min(data.size(), MOST_BYTES)), 0);
}

int receiveFrom(SystemSocket socket, std::span<char> data, sockaddr_in & from)
{
    AddressSize size = sizeof(from);
    return recvfrom(socket, data.data(), int(std::min(data.size(), MOST_BYTES)), 0, reinterpret_cast<sockaddr *>(&from), &size);
}

int waitFor(std::span<const Watched> sockets, std::optional<std::chrono::microseconds> time)
{
    fd_set readable, writable, failed;
    FD_ZERO(&readable);
    FD_ZERO(&writable);
    FD_ZERO(&failed);
    for (const Watched & one : sockets.first(std::min(sockets.size(), MOST_WAITED_FOR)))
    {
        FD_SET(one.socket, one.is_for_writing ? &writable : &readable);
        if (one.is_for_writing) // a refused connection is told only here
            FD_SET(one.socket, &failed);
    }
    const auto left = std::max(time.value_or(std::chrono::microseconds(0)), std::chrono::microseconds(0)).count();
    const timeval wait{long(left / 1'000'000), long(left % 1'000'000)};
    return select(0, &readable, &writable, &failed, time ? &wait : nullptr);
}
}

std::vector<Address> localAddresses()
{
    std::vector<Address> addresses;
    ULONG size = 16 << 10;
    std::vector<ULONG64> memory;
    ULONG result = ERROR_BUFFER_OVERFLOW;
    while (result == ERROR_BUFFER_OVERFLOW)
    {
        memory.resize(size / sizeof(ULONG64) + 1);
        result = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
            reinterpret_cast<IP_ADAPTER_ADDRESSES *>(memory.data()), &size);
    }
    if (result != NO_ERROR)
        return addresses;
    for (const IP_ADAPTER_ADDRESSES * adapter = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(memory.data()); adapter; adapter = adapter->Next)
    {
        if (adapter->OperStatus != IfOperStatusUp || adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
            continue;
        for (const IP_ADAPTER_UNICAST_ADDRESS * address = adapter->FirstUnicastAddress; address; address = address->Next)
            if (address->Address.lpSockaddr->sa_family == AF_INET)
                addresses.push_back(calls::fromSystem(*reinterpret_cast<const sockaddr_in *>(address->Address.lpSockaddr)));
    }
    return addresses;
}

std::vector<Address> neighbours()
{
    std::vector<Address> addresses;
    MIB_IPNET_TABLE2 * table = nullptr;
    if (GetIpNetTable2(AF_INET, &table) != NO_ERROR)
        return addresses;
    for (const MIB_IPNET_ROW2 & row : std::span(table->Table, table->NumEntries))
    {
        const bool is_group = row.PhysicalAddressLength == 0 || row.PhysicalAddress[0] & 1;
        if (!is_group && row.State > NlnsIncomplete && row.State != NlnsPermanent)
            addresses.push_back(calls::fromSystem(row.Address.Ipv4));
    }
    FreeMibTable(table);
    return addresses;
}

std::string computerName()
{
    std::string text(128, '\0');
    DWORD size = DWORD(text.size());
    if (RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography", "MachineGuid", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY,
            nullptr, text.data(), &size) != ERROR_SUCCESS)
    {
        size = DWORD(text.size());
        if (!GetComputerNameA(text.data(), &size))
            return {};
    }
    text.resize(std::min(text.find('\0'), text.size()));
    return text;
}
}
