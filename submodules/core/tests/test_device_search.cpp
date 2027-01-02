#include <array>
#include <atomic>
#include <chrono>
#include <string>
#include <string_view>
#include <thread>
#include <gtest/gtest.h>
#include <device_search.h>
#include <sockets.h>

namespace
{
const std::string SERVICE = "urn:phausis-test:service:Camera:1";
const core::net::Address GROUP{0xEFFFFFFA, 1900};

/// Answers questions to the group like a camera, from this computer.
class AnsweringDevice
{
public:
    AnsweringDevice()
    {
        for (const core::net::Address & local : core::net::localAddresses())
            m_socket.join(GROUP, {local.host});
        m_thread = std::thread([this] { run(); });
    }
    ~AnsweringDevice()
    {
        m_is_ending = true;
        m_thread.join();
    }

    std::atomic<bool> was_asked = false;
private:
    void run()
    {
        const core::net::UdpSocket * const sockets[] = {&m_socket};
        while (!m_is_ending)
        {
            std::array<char, 2048> text;
            if (!core::net::waitFor(sockets, std::chrono::milliseconds(50)))
                continue;
            const auto message = m_socket.receive(text);
            if (!message || !std::string_view(text.data(), message->size).contains("ST: " + SERVICE))
                continue;
            was_asked = true;
            m_socket.send("HTTP/1.1 200 OK\r\nST: urn:another:service:1\r\n\r\n", message->from);
            m_socket.send("HTTP/1.1 200 OK\r\nST: " + SERVICE + "\r\n\r\n", message->from);
        }
    }

    core::net::UdpSocket m_socket{core::net::Address{0, GROUP.port}, true};
    std::atomic<bool> m_is_ending = false;
    std::thread m_thread;
};
}

TEST(DeviceSearch, FindsADeviceThatAnswers)
{
    AnsweringDevice device;
    core::DeviceSearch search(SERVICE);
    std::atomic<int> changes = 0;
    const auto watch = search.watch([&] { ++changes; });
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (changes == 0 && std::chrono::steady_clock::now() < end)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    if (!device.was_asked)
        GTEST_SKIP() << "the network of this computer does not carry messages to a group";
    EXPECT_GE(changes, 1);
    EXPECT_FALSE(search.find().empty());
}
