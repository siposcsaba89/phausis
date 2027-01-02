#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <WinSock2.h>
#include <WS2tcpip.h>
#include <atomic>
#include <cstring>
#include <fstream>
#include <iterator>
#include <regex>
#include <set>
#include <string>
#include <thread>
#include <vector>
#include <gtest/gtest.h>
#include <network_camera.h>

namespace
{
const uint32_t CARD = 0x00020001, FOLDER = 0x10, PHOTO = 0x11, MISSING = 0x12;
const size_t PIECE = 30000;

template <typename Number>
void put(std::string & to, Number value)
{
    to.append(reinterpret_cast<const char *>(&value), sizeof(value));
}

template <typename Number>
Number numberAt(const std::string & data, size_t position)
{
    Number value{};
    if (data.size() >= position + sizeof(Number))
        std::memcpy(&value, data.data() + position, sizeof(Number));
    return value;
}

std::string text(const std::string & ascii)
{
    std::string result(1, char(ascii.empty() ? 0 : ascii.size() + 1));
    for (const char c : ascii)
        put(result, uint16_t(c));
    if (!ascii.empty())
        put(result, uint16_t(0));
    return result;
}

/// Answers like a camera that speaks PTP/IP, on this computer.
class AnsweringCamera
{
public:
    AnsweringCamera()
    {
        WSADATA data;
        WSAStartup(MAKEWORD(2, 2), &data);
        for (size_t i = 0; i < 100'000; ++i)
            photo += char('a' + i % 23);
        m_door = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);
        bind(m_door, reinterpret_cast<const sockaddr *>(&address), sizeof(address));
        listen(m_door, 4);
        int size = sizeof(address);
        getsockname(m_door, reinterpret_cast<sockaddr *>(&address), &size);
        port = ntohs(address.sin_port);
        m_thread = std::thread([this] {
            for (SOCKET command; (command = accept(m_door, nullptr, nullptr)) != INVALID_SOCKET; closesocket(command))
                serve(command);
        });
    }
    ~AnsweringCamera()
    {
        closesocket(m_door);
        m_thread.join();
    }

    uint16_t port = 0;
    std::string photo;
    std::atomic<int> connections = 0;
    std::atomic<int> descriptions = 0;
    std::atomic<int> refusals = 0; /// so many connections are closed at once
    std::atomic<int> closed_sessions = 0;
private:
    static bool receive(SOCKET from, std::string & data, size_t size)
    {
        data.resize(size);
        for (size_t got = 0; got < size;)
        {
            const int count = recv(from, data.data() + got, int(size - got), 0);
            if (count <= 0)
                return false;
            got += size_t(count);
        }
        return true;
    }

    static bool readPacket(SOCKET from, uint32_t & type, std::string & body)
    {
        std::string head;
        if (!receive(from, head, 8))
            return false;
        type = numberAt<uint32_t>(head, 4);
        return receive(from, body, numberAt<uint32_t>(head, 0) - 8);
    }

    static void sendPacket(SOCKET to, uint32_t type, const std::string & body)
    {
        std::string packet;
        put(packet, uint32_t(body.size() + 8));
        put(packet, type);
        packet += body;
        send(to, packet.data(), int(packet.size()), 0);
    }

    void serve(SOCKET command)
    {
        if (refusals > 0)
        {
            --refusals;
            return;
        }
        ++connections;
        uint32_t type = 0;
        std::string body;
        if (!readPacket(command, type, body) || type != 1)
            return;
        std::string welcome;
        put(welcome, uint32_t(7));
        welcome += std::string(16, 'g') + text("EOS").substr(1);
        put(welcome, uint32_t(0x00010000));
        sendPacket(command, 2, welcome);
        const SOCKET events = accept(m_door, nullptr, nullptr);
        if (readPacket(events, type, body) && type == 3 && numberAt<uint32_t>(body, 0) == 7)
            sendPacket(events, 4, {});
        while (readPacket(command, type, body) && type == 6)
            answer(command, numberAt<uint16_t>(body, 4), numberAt<uint32_t>(body, 6), numberAt<uint32_t>(body, 10),
                numberAt<uint32_t>(body, 18));
        closesocket(events);
    }

    void answer(SOCKET command, uint16_t operation, uint32_t transaction, uint32_t first, uint32_t third)
    {
        std::string data;
        uint16_t code = 0x2001;
        if (operation == 0x1003)
            ++closed_sessions;
        else if (operation == 0x1004)
        {
            put(data, uint32_t(1));
            put(data, CARD);
        }
        else if (operation == 0x1005)
            data = std::string(26, '\0') + text("SD") + text("");
        else if (operation == 0x1007)
        {
            put(data, uint32_t(1));
            put(data, third == 0xFFFFFFFF ? FOLDER : PHOTO);
        }
        else if (operation == 0x1008)
        {
            ++descriptions;
            put(data, CARD);
            put(data, uint16_t(first == FOLDER ? 0x3001 : 0xB103));
            put(data, uint16_t(0));
            put(data, uint32_t(first == FOLDER ? 0 : photo.size()));
            data += std::string(40, '\0') + text(first == FOLDER ? "DCIM" : "IMG_0001.CR2") + text("20260130T114803.0") +
                text("20260130T114804.0") + text("");
        }
        else if (operation == 0x1009 && first == PHOTO)
            data = photo;
        else if (operation != 0x1002)
            code = 0x2009;
        if (!data.empty())
        {
            std::string start;
            put(start, transaction);
            put(start, uint64_t(data.size()));
            sendPacket(command, 9, start);
            for (size_t sent = 0; sent < data.size(); sent += PIECE)
            {
                std::string piece;
                put(piece, transaction);
                sendPacket(command, sent + PIECE < data.size() ? 10 : 12, piece + data.substr(sent, PIECE));
            }
        }
        std::string response;
        put(response, code);
        put(response, transaction);
        sendPacket(command, 7, response);
    }

    SOCKET m_door = INVALID_SOCKET;
    std::thread m_thread;
};

std::string readAll(core::CameraDevice & device)
{
    std::string all, block(7001, '\0');
    for (size_t count = 1; count > 0;)
    {
        count = 0;
        if (core::hasFailed(device.read(block, count)))
            return "failed";
        all.append(block, 0, count);
    }
    return all;
}
}

TEST(NetworkCamera, ListsAndReadsAFileThatComesInPieces)
{
    AnsweringCamera camera;
    const std::string card = "00020001", folder = "00020001/00000010", photo = "00020001/00000011";
    {
        const auto device = core::networkCamera("127.0.0.1", camera.port);
        ASSERT_EQ(device->open(), 0u);
        std::vector<std::string> ids;
        EXPECT_EQ(device->list({}, ids), 0u);
        EXPECT_EQ(device->list(card, ids), 0u);
        EXPECT_EQ(device->list(folder, ids), 0u);
        EXPECT_EQ(ids, (std::vector<std::string>{card, folder, photo}));

        core::CameraObject object;
        EXPECT_EQ(device->describe(card, object), 0u);
        EXPECT_EQ(object.name, "SD");
        EXPECT_TRUE(object.is_folder);
        EXPECT_EQ(device->describe(folder, object), 0u);
        EXPECT_EQ(object.name, "DCIM");
        EXPECT_TRUE(object.is_folder);
        EXPECT_EQ(device->describe(photo, object), 0u);
        EXPECT_EQ(object.name, "IMG_0001.CR2");
        EXPECT_FALSE(object.is_folder);
        EXPECT_EQ(object.size, camera.photo.size());
        const auto noon = std::chrono::local_days(std::chrono::year(2026) / 1 / 30) + std::chrono::hours(11) + std::chrono::minutes(48);
        EXPECT_EQ(object.created, noon + std::chrono::seconds(3));
        EXPECT_EQ(object.modified, noon + std::chrono::seconds(4));

        ASSERT_EQ(device->openFile(photo), 0u);
        EXPECT_EQ(readAll(*device), camera.photo);
        device->closeFile();
        EXPECT_TRUE(core::hasFailed(device->openThumbnail(photo))) << "the camera has none";
        EXPECT_TRUE(core::hasFailed(device->openFile(std::format("00020001/{:08X}", MISSING))));
        ASSERT_EQ(device->openFile(photo), 0u);
        EXPECT_EQ(readAll(*device), camera.photo) << "a refused file leaves the connection in order";
        device->closeFile();
        EXPECT_EQ(camera.connections, 1);

        ASSERT_EQ(device->openFile(photo), 0u);
        std::string start(1000, '\0');
        size_t count = 0;
        EXPECT_EQ(device->read(start, count), 0u);
        device->closeFile();
        ASSERT_EQ(device->openFile(photo), 0u) << "a small file that was given up does not cost the connection";
        EXPECT_EQ(readAll(*device), camera.photo);
        device->closeFile();
        EXPECT_EQ(camera.connections, 1);

        camera.refusals = 2;
        device->cancel();
        ASSERT_EQ(device->openFile(photo), 0u) << "the camera does not take a new connection at once";
        EXPECT_EQ(readAll(*device), camera.photo);
        device->closeFile();
        EXPECT_EQ(camera.refusals, 0);
        EXPECT_EQ(camera.connections, 2);
        EXPECT_EQ(camera.closed_sessions, 0);
    }
    EXPECT_EQ(camera.closed_sessions, 1);
}

TEST(NetworkCamera, RemembersTheFilesUntilTheCardIsAnother)
{
    AnsweringCamera camera;
    const auto sizeOfPhoto = [&] {
        const auto device = core::networkCamera("127.0.0.1", camera.port);
        EXPECT_EQ(device->open(), 0u);
        core::CameraObject folder, photo;
        for (int i = 0; i < 3; ++i)
        {
            EXPECT_EQ(device->describe("00020001/00000010", folder), 0u);
            EXPECT_EQ(device->describe("00020001/00000011", photo), 0u);
        }
        EXPECT_TRUE(folder.is_folder);
        EXPECT_EQ(photo.name, "IMG_0001.CR2");
        return photo.size;
    };
    EXPECT_EQ(sizeOfPhoto(), camera.photo.size());
    EXPECT_EQ(camera.descriptions, 2);
    EXPECT_EQ(sizeOfPhoto(), camera.photo.size());
    EXPECT_EQ(camera.descriptions, 4) << "only the samples";
    camera.photo += "another card";
    EXPECT_EQ(sizeOfPhoto(), camera.photo.size());
}

/// The photos on the camera are perhaps the only ones, so the code that talks to it must not even know an operation that changes them.
TEST(NetworkCamera, KnowsOnlyOperationsThatRead)
{
    std::ifstream file(std::filesystem::path(CORE_SOURCES) / "network_camera.cpp", std::ios::binary);
    const std::string code(std::istreambuf_iterator<char>(file), {});
    ASSERT_FALSE(code.empty());
    const std::set<std::string> allowed = {"0x1002", "0x1003", "0x1004", "0x1005", "0x1007", "0x1008", "0x1009", "0x100A"};
    const std::regex operation("0x[19][0-9A-Fa-f]{3}\\b");
    for (std::sregex_iterator it(code.begin(), code.end(), operation), end; it != end; ++it)
        EXPECT_TRUE(allowed.contains(it->str())) << it->str();
    EXPECT_TRUE(code.contains("const uint32_t data_comes_in = 1;"));
    EXPECT_EQ(code.find("put(request, "), code.find("put(request, data_comes_in)")) << "no request sends data to the camera";
}
