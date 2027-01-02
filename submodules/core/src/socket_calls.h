#pragma once

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <WinSock2.h>
#include <WS2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#endif
#include <sockets.h>

/// What differs between the systems, only for sockets.cpp.
namespace core::net::calls
{
#ifdef _WIN32
using SystemSocket = SOCKET;
using AddressSize = int;
#else
using SystemSocket = int;
using AddressSize = socklen_t;
#endif

inline sockaddr_in toSystem(const Address & address)
{
    sockaddr_in result{};
    result.sin_family = AF_INET;
    result.sin_port = htons(address.port);
    result.sin_addr.s_addr = htonl(address.host);
    return result;
}

inline Address fromSystem(const sockaddr_in & address)
{
    return {ntohl(address.sin_addr.s_addr), ntohs(address.sin_port)};
}

struct Watched
{
    SystemSocket socket{};
    bool is_for_writing = false;
};

/// Before everything else. False when there is no network.
bool start();
void close(SystemSocket socket);
void shutDown(SystemSocket socket);
void setWaiting(SystemSocket socket, bool is_waiting);
/// After a call that did not wait.
bool isStillConnecting();
/// The number of bytes, zero when the connection has ended, less after an error.
int send(SystemSocket socket, std::string_view data);
int receive(SystemSocket socket, std::span<char> data);
int receiveFrom(SystemSocket socket, std::span<char> data, sockaddr_in & from);
/// How many are ready, at most MOST_WAITED_FOR of them. Zero when the time is over, less after an error.
int waitFor(std::span<const Watched> sockets, std::optional<std::chrono::microseconds> time);
}
