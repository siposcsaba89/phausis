#include <network_camera.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <WinSock2.h>
#include <WS2tcpip.h>
#include <Windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstring>
#include <format>
#include <initializer_list>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string_view>
#include <thread>
#include <utility>

/// Nothing in this file may be able to change a camera. A test allows only the operations it knows.
namespace core
{
namespace
{
using std::chrono::steady_clock;

const uint16_t CAMERA_PORT = 15740;
const char * const SEARCH_GROUP = "239.255.255.250";
const uint16_t SEARCH_PORT = 1900;
const std::string_view CANON_SERVICE = "urn:schemas-canon-com:service:ICPO-WFTEOSSystemService:1";
/// A camera may wait so long with its answer to a search. It is sent with the question.
const std::chrono::seconds ANSWER_TIME{1};
/// The 77D heard 4 of 10 questions to the group, and its answers took up to 5 s.
const int QUESTIONS = 10;
const std::chrono::milliseconds CANCEL_LOOK{100};
/// A new connection to the 77D took up to 7 s.
const std::chrono::seconds RECONNECT_TIME{10};
const std::chrono::milliseconds RECONNECT_PAUSE{500};
/// Reading so much to its end takes less time than a new connection, at the 1.9 MB/s of the 77D.
const uint64_t LARGEST_REST = 4 << 20;
const std::string_view ID_START = "ptpip:";
const char * const CAMERA_NAME = "Canon camera on Wi-Fi";
const size_t LARGEST_ANSWER = 16 << 20;
const uint32_t PROTOCOL_VERSION = 0x00010000;
const uint32_t SESSION = 1;
const uint32_t NO_PARENT = 0xFFFFFFFF;
const uint16_t FOLDER_FORMAT = 0x3001;

enum Packet : uint32_t
{
    INIT_COMMAND = 1,
    INIT_COMMAND_ACK = 2,
    INIT_EVENT = 3,
    INIT_EVENT_ACK = 4,
    INIT_FAIL = 5,
    REQUEST = 6,
    RESPONSE = 7,
    START_DATA = 9,
    DATA = 10,
    END_DATA = 12
};

enum Operation : uint16_t
{
    OPEN_SESSION = 0x1002,
    CLOSE_SESSION = 0x1003,
    GET_STORAGE_IDS = 0x1004,
    GET_STORAGE_INFO = 0x1005,
    GET_OBJECT_HANDLES = 0x1007,
    GET_OBJECT_INFO = 0x1008,
    GET_OBJECT = 0x1009,
    GET_THUMB = 0x100A
};

enum Answer : uint16_t
{
    ANSWER_OK = 0x2001,
    ANSWER_ACCESS_DENIED = 0x200F,
    ANSWER_BUSY = 0x2019,
    ANSWER_SESSION_IS_OPEN = 0x201E
};

enum Status : DeviceStatus
{
    OK = 0,
    ACCESS_DENIED = 0x80070005,
    BAD_ANSWER = 0x8007000D,
    BAD_ID = 0x80070057,
    BUSY = 0x800700AA,
    NOT_CONNECTED = 0x8007048F,
    CANCELLED = 0x800704C7,
    REFUSED = 0xA0040000 /// with the answer of the camera in the low bits
};

bool startSockets()
{
    static const bool started = [] {
        WSADATA data;
        return WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    return started;
}

std::string toUtf8(const std::wstring & text)
{
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
    std::string result(size_t(std::max(size, 0)), '\0');
    if (size > 0)
        WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), result.data(), size, nullptr, nullptr);
    return result;
}

template <typename Number>
void put(std::string & to, Number value)
{
    to.append(reinterpret_cast<const char *>(&value), sizeof(value));
}

/// The numbers and texts of an answer, one after another. Past the end everything is zero.
class Fields
{
public:
    explicit Fields(std::string_view data) : m_data(data) {}

    template <typename Number>
    Number number()
    {
        Number value{};
        if (!has(sizeof(Number)))
            return value;
        std::memcpy(&value, m_data.data(), sizeof(Number));
        m_data.remove_prefix(sizeof(Number));
        return value;
    }

    template <typename Number>
    std::vector<Number> numbers()
    {
        const uint32_t count = number<uint32_t>();
        std::vector<Number> values;
        if (!has(size_t(count) * sizeof(Number)))
            return values;
        for (uint32_t i = 0; i < count; ++i)
            values.push_back(number<Number>());
        return values;
    }

    std::string text()
    {
        const size_t count = number<uint8_t>();
        if (!has(count * 2))
            return {};
        std::wstring wide(count, L'\0');
        std::memcpy(wide.data(), m_data.data(), count * 2);
        m_data.remove_prefix(count * 2);
        wide.resize(std::min(wide.find(L'\0'), wide.size()));
        return toUtf8(wide);
    }

    void skip(size_t count)
    {
        if (has(count))
            m_data.remove_prefix(count);
    }

    bool isComplete() const { return m_is_complete; }
private:
    bool has(size_t count)
    {
        if (m_data.size() >= count)
            return true;
        m_is_complete = false;
        m_data = {};
        return false;
    }

    std::string_view m_data;
    bool m_is_complete = true;
};

/// As the camera writes it: 20260130T114803.0
std::optional<std::chrono::local_seconds> timeOf(const std::string & text)
{
    if (text.size() < 15 || text[8] != 'T')
        return std::nullopt;
    const auto part = [&](size_t start, size_t count) {
        int value = 0;
        const char * const first = text.data() + start;
        const auto read = std::from_chars(first, first + count, value);
        return read.ec == std::errc() && read.ptr == first + count ? value : -1;
    };
    const int year = part(0, 4), month = part(4, 2), day = part(6, 2), hour = part(9, 2), minute = part(11, 2), second = part(13, 2);
    const std::chrono::year_month_day date{std::chrono::year(year), std::chrono::month(unsigned(std::max(month, 0))),
        std::chrono::day(unsigned(std::max(day, 0)))};
    if (year < 0 || !date.ok() || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59)
        return std::nullopt;
    return std::chrono::local_days(date) + std::chrono::hours(hour) + std::chrono::minutes(minute) + std::chrono::seconds(second);
}

struct Place
{
    uint32_t storage = 0;
    std::optional<uint32_t> object = {};
};

std::string idOf(uint32_t storage)
{
    return std::format("{:08X}", storage);
}

std::string idOf(uint32_t storage, uint32_t object)
{
    return std::format("{:08X}/{:08X}", storage, object);
}

std::optional<Place> placeOf(const std::string & id)
{
    const auto number = [&](size_t start) -> std::optional<uint32_t> {
        uint32_t value = 0;
        const char * const first = id.data() + start;
        const auto read = std::from_chars(first, first + 8, value, 16);
        return read.ec == std::errc() && read.ptr == first + 8 ? std::optional(value) : std::nullopt;
    };
    if (id.size() == 8)
        return number(0).transform([](uint32_t storage) { return Place{storage}; });
    if (id.size() != 17 || id[8] != '/' || !number(0) || !number(9))
        return std::nullopt;
    return Place{*number(0), number(9)};
}

sockaddr_in addressOf(const std::string & text, uint16_t port)
{
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    inet_pton(AF_INET, text.c_str(), &address.sin_addr);
    return address;
}

/// The same for this computer every time, because the camera remembers whom its owner allowed.
std::array<char, 16> computerId()
{
    std::wstring text(64, L'\0');
    DWORD size = DWORD(text.size() * sizeof(wchar_t));
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY,
            nullptr, text.data(), &size) != ERROR_SUCCESS)
    {
        size = DWORD(text.size());
        if (!GetComputerNameW(text.data(), &size))
            text.clear();
    }
    text.resize(std::min(text.find(L'\0'), text.size()));
    std::array<char, 16> id{};
    for (size_t half = 0; half < 2; ++half)
    {
        uint64_t hash = 0xCBF29CE484222325 + half;
        for (const wchar_t c : L"Phausis" + text)
            hash = (hash ^ c) * 0x100000001B3;
        std::memcpy(id.data() + half * 8, &hash, 8);
    }
    return id;
}

/// Cameras that answered. One with an open connection stays, because it has more to do than to answer questions.
class KnownCameras
{
public:
    /// True when it is new.
    bool answered(const std::string & address)
    {
        const std::lock_guard lock(m_mutex);
        return m_unanswered.insert_or_assign(address, 0).second;
    }
    bool saidGoodbye(const std::string & address)
    {
        const std::lock_guard lock(m_mutex);
        return !m_connected.contains(address) && m_unanswered.erase(address) > 0;
    }
    /// Forgets those that were silent for too long and gives the others.
    std::set<std::string> startQuestion()
    {
        const std::lock_guard lock(m_mutex);
        for (auto & [address, count] : m_unanswered)
            count = m_connected.contains(address) ? 0 : count + 1;
        std::erase_if(m_unanswered, [](const auto & camera) { return camera.second > QUESTIONS; });
        return addresses();
    }
    bool hasSilent() const
    {
        const std::lock_guard lock(m_mutex);
        return std::ranges::any_of(m_unanswered, [](const auto & camera) { return camera.second > 0; });
    }
    std::set<std::string> all() const
    {
        const std::lock_guard lock(m_mutex);
        return addresses();
    }
    void connected(const std::string & address)
    {
        const std::lock_guard lock(m_mutex);
        m_connected.insert(address);
    }
    void disconnected(const std::string & address)
    {
        const std::lock_guard lock(m_mutex);
        if (const auto found = m_connected.find(address); found != m_connected.end())
            m_connected.erase(found);
    }
private:
    std::set<std::string> addresses() const
    {
        std::set<std::string> result;
        for (const auto & [address, count] : m_unanswered)
            result.insert(address);
        return result;
    }

    mutable std::mutex m_mutex;
    std::map<std::string, int> m_unanswered; /// questions since the last answer
    std::multiset<std::string> m_connected;
};

KnownCameras & knownCameras()
{
    static KnownCameras cameras;
    return cameras;
}

class ConnectedMark
{
public:
    explicit ConnectedMark(std::string address) : m_address(std::move(address)) { knownCameras().connected(m_address); }
    ~ConnectedMark() { knownCameras().disconnected(m_address); }
    ConnectedMark(const ConnectedMark &) = delete;
    ConnectedMark & operator=(const ConnectedMark &) = delete;
private:
    const std::string m_address;
};

std::string textOf(const in_addr & address)
{
    std::array<char, INET_ADDRSTRLEN> text{};
    return inet_ntop(AF_INET, &address, text.data(), text.size()) ? text.data() : std::string();
}

class Connection
{
public:
    ~Connection() { close(); }

    /// Gives up when the other value becomes true.
    bool open(const sockaddr_in & to, const std::atomic<bool> & is_given_up)
    {
        close();
        if (!startSockets())
            return false;
        const SOCKET created = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (created == INVALID_SOCKET)
            return false;
        u_long no_waiting = 1;
        ioctlsocket(created, FIONBIO, &no_waiting);
        bool is_connected = connect(created, reinterpret_cast<const sockaddr *>(&to), sizeof(to)) == 0;
        bool is_waiting = !is_connected && WSAGetLastError() == WSAEWOULDBLOCK;
        while (is_waiting && !is_given_up)
        {
            fd_set writable, failed;
            FD_ZERO(&writable);
            FD_ZERO(&failed);
            FD_SET(created, &writable);
            FD_SET(created, &failed);
            timeval wait{0, long(std::chrono::microseconds(CANCEL_LOOK).count())};
            const int found = select(0, nullptr, &writable, &failed, &wait);
            is_connected = found > 0 && FD_ISSET(created, &writable) && !FD_ISSET(created, &failed);
            is_waiting = found == 0;
        }
        no_waiting = 0;
        ioctlsocket(created, FIONBIO, &no_waiting);
        const BOOL at_once = TRUE;
        setsockopt(created, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&at_once), sizeof(at_once));
        if (!is_connected)
        {
            closesocket(created);
            return false;
        }
        const std::lock_guard lock(m_mutex);
        m_socket = created;
        return true;
    }

    bool send(std::string_view data)
    {
        while (!data.empty())
        {
            const int sent = ::send(m_socket, data.data(), int(std::min<size_t>(data.size(), 1 << 20)), 0);
            if (sent <= 0)
                return false;
            data.remove_prefix(size_t(sent));
        }
        return true;
    }

    /// At least one byte, or none when the connection has ended.
    size_t receiveSome(std::span<char> data)
    {
        const int got = recv(m_socket, data.data(), int(std::min<size_t>(data.size(), 1 << 20)), 0);
        return got > 0 ? size_t(got) : 0;
    }

    bool receive(std::span<char> data)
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

    /// From any thread. It ends a call that waits.
    void shutDown()
    {
        const std::lock_guard lock(m_mutex);
        if (m_socket != INVALID_SOCKET)
            shutdown(m_socket, SD_BOTH);
    }

    void close()
    {
        const std::lock_guard lock(m_mutex);
        if (m_socket != INVALID_SOCKET)
            closesocket(m_socket);
        m_socket = INVALID_SOCKET;
    }
private:
    std::mutex m_mutex; /// for closing and shutting down
    SOCKET m_socket = INVALID_SOCKET;
};

struct Head
{
    uint32_t length = 0;
    uint32_t type = 0;
};

bool sendPacket(Connection & connection, Packet type, const std::string & body)
{
    std::string packet;
    put(packet, uint32_t(body.size() + sizeof(Head)));
    put(packet, uint32_t(type));
    return connection.send(packet + body);
}

bool readHead(Connection & connection, Head & head)
{
    std::array<char, sizeof(Head)> bytes;
    if (!connection.receive(bytes))
        return false;
    std::memcpy(&head, bytes.data(), sizeof(Head));
    return head.length >= sizeof(Head);
}

bool readBody(Connection & connection, const Head & head, std::string & body)
{
    const size_t size = head.length - sizeof(Head);
    if (size > LARGEST_ANSWER)
        return false;
    body.resize(size);
    return connection.receive(body);
}

/// What the cameras said about their files, until the program ends, because every question takes time on Wi-Fi.
class RememberedObjects
{
public:
    std::optional<CameraObject> find(uint32_t handle) const
    {
        const std::lock_guard lock(m_mutex);
        const auto found = m_objects.find(handle);
        return found == m_objects.end() ? std::nullopt : std::optional(found->second);
    }
    void add(uint32_t handle, const CameraObject & object)
    {
        const std::lock_guard lock(m_mutex);
        m_objects[handle] = object;
    }
    void forget(uint32_t handle)
    {
        const std::lock_guard lock(m_mutex);
        m_objects.erase(handle);
    }
    void clear()
    {
        const std::lock_guard lock(m_mutex);
        m_objects.clear();
    }
    /// From the first to the last.
    std::vector<std::pair<uint32_t, CameraObject>> samples() const
    {
        const std::lock_guard lock(m_mutex);
        std::vector<std::pair<uint32_t, CameraObject>> all(m_objects.begin(), m_objects.end()), result;
        const size_t count = std::min(all.size(), SAMPLES);
        for (size_t i = 0; i < count; ++i)
            result.push_back(all[count == 1 ? 0 : i * (all.size() - 1) / (count - 1)]);
        return result;
    }

    static std::shared_ptr<RememberedObjects> of(const sockaddr_in & camera)
    {
        static std::mutex mutex;
        static std::map<std::pair<uint32_t, uint16_t>, std::shared_ptr<RememberedObjects>> cameras;
        const std::lock_guard lock(mutex);
        std::shared_ptr<RememberedObjects> & objects = cameras[{camera.sin_addr.s_addr, camera.sin_port}];
        if (!objects)
            objects = std::make_shared<RememberedObjects>();
        return objects;
    }
private:
    static constexpr size_t SAMPLES = 8;

    mutable std::mutex m_mutex;
    std::map<uint32_t, CameraObject> m_objects;
};

class NetworkCamera final : public CameraDevice
{
public:
    explicit NetworkCamera(const sockaddr_in & address) : m_address(address) {}
    ~NetworkCamera() override
    {
        std::string nothing;
        if (m_was_open && !m_needs_connection && !m_has_rest && !m_is_cancelled)
            run(CLOSE_SESSION, {}, nothing);
    }

    DeviceStatus open() override
    {
        m_was_open = true;
        m_is_cancelled = false;
        return connect();
    }

    DeviceStatus list(const std::string & folder, std::vector<std::string> & ids) override
    {
        std::string data;
        if (folder.empty())
        {
            const DeviceStatus status = call(GET_STORAGE_IDS, {}, data);
            for (const uint32_t storage : Fields(data).numbers<uint32_t>())
                ids.push_back(idOf(storage));
            return status;
        }
        const auto place = placeOf(folder);
        if (!place)
            return BAD_ID;
        const DeviceStatus status = call(GET_OBJECT_HANDLES, {place->storage, 0, place->object.value_or(NO_PARENT)}, data);
        for (const uint32_t object : Fields(data).numbers<uint32_t>())
            ids.push_back(idOf(place->storage, object));
        return status;
    }

    DeviceStatus describe(const std::string & id, CameraObject & object) override
    {
        std::string data;
        if (id.empty())
            return call(GET_STORAGE_IDS, {}, data);
        const auto place = placeOf(id);
        if (!place)
            return BAD_ID;
        if (!place->object)
        {
            const DeviceStatus status = call(GET_STORAGE_INFO, {place->storage}, data);
            Fields fields(data);
            fields.skip(26);
            const std::string description = fields.text(), label = fields.text();
            object.name = !description.empty() ? description : !label.empty() ? label : "Card";
            object.is_folder = true;
            return status;
        }
        if (const DeviceStatus checked = checkRemembered(); hasFailed(checked))
            return checked;
        if (const auto remembered = m_remembered->find(*place->object))
        {
            object = *remembered;
            return OK;
        }
        const DeviceStatus status = describeObject(*place->object, object);
        if (!hasFailed(status))
            m_remembered->add(*place->object, object);
        return status;
    }

    DeviceStatus openFile(const std::string & id) override
    {
        return openStream(GET_OBJECT, id);
    }

    DeviceStatus openThumbnail(const std::string & id) override
    {
        return openStream(GET_THUMB, id);
    }

    DeviceStatus read(std::span<char> data, size_t & count) override
    {
        count = 0;
        if (!m_is_reading)
            return lost();
        if (const DeviceStatus status = toNextBytes(); hasFailed(status))
            return status;
        if (m_waiting == 0)
            return statusOf(*m_answer);
        count = m_command.receiveSome(data.first(std::min<size_t>(data.size(), m_waiting)));
        if (count == 0)
            return lost();
        m_waiting -= uint32_t(count);
        m_left -= std::min<uint64_t>(m_left, count);
        ++m_signs;
        return OK;
    }

    void closeFile() override
    {
        if (m_is_reading && !m_answer)
            (m_left <= LARGEST_REST ? m_has_rest : m_needs_connection) = true;
        m_is_reading = false;
    }

    void cancel() override
    {
        m_is_cancelled = true;
        m_command.shutDown();
        m_events.shutDown();
    }

    uint64_t signsOfLife() const override { return m_signs; }
private:
    DeviceStatus describeObject(uint32_t handle, CameraObject & object)
    {
        std::string data;
        const DeviceStatus status = call(GET_OBJECT_INFO, {handle}, data);
        if (hasFailed(status))
            return status;
        Fields fields(data);
        fields.skip(4);
        object.is_folder = fields.number<uint16_t>() == FOLDER_FORMAT;
        fields.skip(2);
        object.size = fields.number<uint32_t>();
        fields.skip(40);
        object.name = fields.text();
        object.created = timeOf(fields.text());
        object.modified = timeOf(fields.text());
        return fields.isComplete() ? OK : broken();
    }

    /// The card can be another one after every new connection, and the 77D makes the handles from the numbers of the files.
    DeviceStatus checkRemembered()
    {
        if (const DeviceStatus ready = prepare(); hasFailed(ready))
            return ready;
        if (m_has_checked)
            return OK;
        bool is_same_card = false;
        for (const auto & [handle, old] : m_remembered->samples())
        {
            CameraObject now;
            const DeviceStatus status = describeObject(handle, now);
            if (hasFailed(status) && (m_needs_connection || status == BUSY))
                return status;
            if (hasFailed(status))
            {
                m_remembered->forget(handle);
                continue;
            }
            is_same_card = now.name == old.name && now.size == old.size && now.created == old.created;
            if (!is_same_card)
                break;
        }
        if (!is_same_card)
            m_remembered->clear();
        m_has_checked = true;
        return OK;
    }

    DeviceStatus connect()
    {
        m_mark.reset();
        m_has_checked = false;
        m_needs_connection = true;
        m_has_rest = false;
        m_is_reading = false;
        // The camera takes no new connection while it has the old one.
        m_events.close();
        if (!m_command.open(m_address, m_is_cancelled))
            return lost();
        const std::array<char, 16> id = computerId();
        std::string hello(id.begin(), id.end());
        for (const wchar_t c : std::wstring_view(L"Phausis\0", 8))
            put(hello, c);
        put(hello, PROTOCOL_VERSION);
        Head head;
        std::string body;
        if (!sendPacket(m_command, INIT_COMMAND, hello) || !readHead(m_command, head) || !readBody(m_command, head, body))
            return lost();
        if (head.type == INIT_FAIL)
            return ACCESS_DENIED;
        if (head.type != INIT_COMMAND_ACK || body.size() < sizeof(uint32_t))
            return BAD_ANSWER;
        ++m_signs;
        if (!m_events.open(m_address, m_is_cancelled) || !sendPacket(m_events, INIT_EVENT, body.substr(0, sizeof(uint32_t))) ||
            !readHead(m_events, head) || !readBody(m_events, head, body))
            return lost();
        if (head.type != INIT_EVENT_ACK)
            return BAD_ANSWER;
        m_transaction = 0;
        std::string nothing;
        DeviceStatus session = run(OPEN_SESSION, {SESSION}, nothing);
        if (session == statusOf(ANSWER_SESSION_IS_OPEN))
            session = OK;
        m_needs_connection = hasFailed(session);
        if (!m_needs_connection)
            m_mark.emplace(textOf(m_address.sin_addr));
        return session;
    }

    DeviceStatus prepare()
    {
        if (!m_was_open)
            return NOT_CONNECTED;
        if (m_is_cancelled.exchange(false) || m_needs_connection || (m_has_rest && !readRest()))
            return connectAgain();
        return OK;
    }

    /// The camera needs some time until it has noticed that the old connection has ended.
    DeviceStatus connectAgain()
    {
        const auto end = steady_clock::now() + RECONNECT_TIME;
        for (;;)
        {
            const DeviceStatus status = connect();
            if (!hasFailed(status) || m_is_cancelled || steady_clock::now() >= end)
                return status;
            ++m_signs;
            std::this_thread::sleep_for(RECONNECT_PAUSE);
        }
    }

    /// Of a file that was given up. False when the connection is lost.
    bool readRest()
    {
        std::array<char, 16 << 10> nothing;
        while (!hasFailed(toNextBytes()))
        {
            if (m_waiting == 0)
            {
                m_has_rest = false;
                return true;
            }
            const size_t count = m_command.receiveSome(std::span(nothing).first(std::min<size_t>(nothing.size(), m_waiting)));
            if (count == 0)
                return false;
            m_waiting -= uint32_t(count);
        }
        return false;
    }

    DeviceStatus call(Operation operation, std::initializer_list<uint32_t> parameters, std::string & data)
    {
        if (const DeviceStatus ready = prepare(); hasFailed(ready))
            return ready;
        return run(operation, parameters, data);
    }

    DeviceStatus run(Operation operation, std::initializer_list<uint32_t> parameters, std::string & data)
    {
        if (const DeviceStatus asked = ask(operation, parameters); hasFailed(asked))
            return asked;
        for (;;)
        {
            if (const DeviceStatus status = toNextBytes(); hasFailed(status))
                return status;
            if (m_waiting == 0)
                return statusOf(*m_answer);
            if (data.size() + m_waiting > LARGEST_ANSWER)
                return broken();
            const size_t old_size = data.size();
            data.resize(old_size + m_waiting);
            if (!m_command.receive(std::span(data).subspan(old_size)))
                return lost();
            m_waiting = 0;
        }
    }

    DeviceStatus ask(Operation operation, std::initializer_list<uint32_t> parameters)
    {
        const uint32_t data_comes_in = 1;
        std::string request;
        put(request, data_comes_in);
        put(request, uint16_t(operation));
        put(request, m_transaction);
        for (const uint32_t parameter : parameters)
            put(request, parameter);
        m_waiting = 0;
        m_left = UINT64_MAX;
        m_answer.reset();
        return sendPacket(m_command, REQUEST, request) ? OK : lost();
    }

    /// Reads until bytes of the data wait or the camera has given its answer.
    DeviceStatus toNextBytes()
    {
        while (m_waiting == 0 && !m_answer)
        {
            Head head;
            if (!readHead(m_command, head))
                return lost();
            ++m_signs;
            const uint32_t size = head.length - uint32_t(sizeof(Head));
            if (head.type == DATA || head.type == END_DATA)
            {
                std::array<char, sizeof(uint32_t)> transaction;
                if (size < transaction.size() || !m_command.receive(transaction))
                    return lost();
                if (Fields(std::string_view(transaction.data(), transaction.size())).number<uint32_t>() != m_transaction)
                    return broken();
                m_waiting = size - uint32_t(transaction.size());
                continue;
            }
            std::string body;
            if (!readBody(m_command, head, body))
                return lost();
            Fields fields(body);
            if (head.type == START_DATA)
            {
                fields.skip(sizeof(m_transaction));
                const uint64_t size = fields.number<uint64_t>();
                m_left = fields.isComplete() ? size : UINT64_MAX;
            }
            if (head.type != RESPONSE)
                continue;
            const uint16_t answer = fields.number<uint16_t>();
            if (fields.number<uint32_t>() != m_transaction || !fields.isComplete())
                return broken();
            m_answer = answer;
            ++m_transaction;
        }
        return OK;
    }

    DeviceStatus openStream(Operation operation, const std::string & id)
    {
        const auto place = placeOf(id);
        if (!place || !place->object)
            return BAD_ID;
        if (const DeviceStatus ready = prepare(); hasFailed(ready))
            return ready;
        if (const DeviceStatus asked = ask(operation, {*place->object}); hasFailed(asked))
            return asked;
        if (const DeviceStatus status = toNextBytes(); hasFailed(status))
            return status;
        if (m_waiting == 0 && hasFailed(statusOf(*m_answer)))
            return statusOf(*m_answer);
        if (const auto remembered = m_remembered->find(*place->object);
            operation == GET_OBJECT && remembered && m_left != UINT64_MAX && m_left != remembered->size)
            m_remembered->clear();
        m_is_reading = true;
        return OK;
    }

    static DeviceStatus statusOf(uint16_t answer)
    {
        switch (answer)
        {
        case ANSWER_OK: return OK;
        case ANSWER_BUSY: return BUSY;
        case ANSWER_ACCESS_DENIED: return ACCESS_DENIED;
        default: return REFUSED | answer;
        }
    }

    DeviceStatus lost()
    {
        m_needs_connection = true;
        m_mark.reset();
        return m_is_cancelled ? CANCELLED : NOT_CONNECTED;
    }

    /// The camera and this side do not agree any more about where an answer ends.
    DeviceStatus broken()
    {
        m_needs_connection = true;
        return BAD_ANSWER;
    }

    const sockaddr_in m_address;
    const std::shared_ptr<RememberedObjects> m_remembered = RememberedObjects::of(m_address);
    bool m_has_checked = false; /// that what is remembered is about this card
    Connection m_command;
    Connection m_events;
    std::optional<ConnectedMark> m_mark;
    std::atomic<bool> m_is_cancelled = false;
    std::atomic<uint64_t> m_signs = 0;
    bool m_was_open = false;
    bool m_needs_connection = true;
    bool m_is_reading = false;
    bool m_has_rest = false; /// the camera still sends a file that nobody wants any more
    uint64_t m_left = 0; /// of the file, the largest number when the camera did not tell its size
    uint32_t m_transaction = 0;
    uint32_t m_waiting = 0; /// bytes of the data packet that were not read yet
    std::optional<uint16_t> m_answer; /// of the operation that runs
};

std::vector<in_addr> localAddresses()
{
    std::vector<in_addr> addresses;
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
                addresses.push_back(reinterpret_cast<const sockaddr_in *>(address->Address.lpSockaddr)->sin_addr);
    }
    return addresses;
}

/// Devices this computer has talked to. Asked directly, a camera answers reliably. A question to the group often gets lost on Wi-Fi.
std::vector<in_addr> neighbours()
{
    std::vector<in_addr> addresses;
    MIB_IPNET_TABLE2 * table = nullptr;
    if (GetIpNetTable2(AF_INET, &table) != NO_ERROR)
        return addresses;
    for (const MIB_IPNET_ROW2 & row : std::span(table->Table, table->NumEntries))
    {
        const bool is_group = row.PhysicalAddressLength == 0 || row.PhysicalAddress[0] & 1;
        if (!is_group && row.State > NlnsIncomplete && row.State != NlnsPermanent)
            addresses.push_back(row.Address.Ipv4.sin_addr);
    }
    FreeMibTable(table);
    return addresses;
}

class Search
{
public:
    Search()
    {
        m_direct = newSocket({});
        m_listener = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        const BOOL shared = TRUE;
        setsockopt(m_listener, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&shared), sizeof(shared));
        sockaddr_in any{};
        any.sin_family = AF_INET;
        any.sin_port = htons(SEARCH_PORT);
        if (m_listener != INVALID_SOCKET && bind(m_listener, reinterpret_cast<const sockaddr *>(&any), sizeof(any)) != 0)
            closesocket(std::exchange(m_listener, INVALID_SOCKET));
    }
    ~Search()
    {
        for (const auto & [local, asking] : m_asking)
            closesocket(asking);
        for (const SOCKET other : {m_direct, m_listener})
            if (other != INVALID_SOCKET)
                closesocket(other);
    }
    Search(const Search &) = delete;
    Search & operator=(const Search &) = delete;

    void ask()
    {
        followNetworks();
        const sockaddr_in group = addressOf(SEARCH_GROUP, SEARCH_PORT);
        for (const auto & [local, asking] : m_asking)
            send(asking, group);
        std::set<std::string> others;
        for (const in_addr & address : neighbours())
            others.insert(textOf(address));
        for (const std::string & camera : knownCameras().startQuestion())
            others.insert(camera);
        for (const std::string & address : others)
            send(m_direct, addressOf(address, SEARCH_PORT));
    }

    /// Waits for answers until the time has come, or until the other socket gets something.
    void receive(std::optional<steady_clock::time_point> end, SOCKET other = INVALID_SOCKET)
    {
        for (;;)
        {
            fd_set readable;
            FD_ZERO(&readable);
            std::vector<SOCKET> sockets = {m_direct, m_listener};
            for (const auto & [local, asking] : m_asking)
                sockets.push_back(asking);
            std::erase(sockets, INVALID_SOCKET);
            for (const SOCKET one : sockets)
                FD_SET(one, &readable);
            if (other != INVALID_SOCKET)
                FD_SET(other, &readable);
            const auto left = !end ? std::chrono::microseconds(0) :
                std::max(std::chrono::duration_cast<std::chrono::microseconds>(*end - steady_clock::now()), std::chrono::microseconds(0));
            const timeval wait{long(left.count() / 1'000'000), long(left.count() % 1'000'000)};
            if (readable.fd_count == 0)
                return std::this_thread::sleep_for(left);
            if (select(0, &readable, nullptr, nullptr, end ? &wait : nullptr) <= 0)
                return std::this_thread::sleep_until(end.value_or(steady_clock::now() + ANSWER_TIME));
            bool has_changed = false;
            for (const SOCKET one : sockets)
                if (FD_ISSET(one, &readable))
                    has_changed |= take(one);
            if (has_changed || (other != INVALID_SOCKET && FD_ISSET(other, &readable)) || (end && steady_clock::now() >= *end))
                return;
        }
    }
private:
    static SOCKET newSocket(const in_addr & local)
    {
        const SOCKET created = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        sockaddr_in from{};
        from.sin_family = AF_INET;
        from.sin_addr = local;
        if (created == INVALID_SOCKET || bind(created, reinterpret_cast<const sockaddr *>(&from), sizeof(from)) == 0)
            return created;
        closesocket(created);
        return INVALID_SOCKET;
    }

    static void send(SOCKET from, const sockaddr_in & to)
    {
        static const std::string question = std::format("M-SEARCH * HTTP/1.1\r\nHOST: {}:{}\r\nMAN: \"ssdp:discover\"\r\nMX: {}\r\n"
            "ST: {}\r\n\r\n", SEARCH_GROUP, SEARCH_PORT, ANSWER_TIME.count(), CANON_SERVICE);
        sendto(from, question.data(), int(question.size()), 0, reinterpret_cast<const sockaddr *>(&to), sizeof(to));
    }

    /// An answer can come seconds late, so the sockets stay open for as long as the computer has the address.
    void followNetworks()
    {
        std::map<std::string, in_addr> now;
        for (const in_addr & local : localAddresses())
            now.emplace(textOf(local), local);
        std::erase_if(m_asking, [&](const auto & asking) {
            const bool is_gone = !now.contains(asking.first);
            if (is_gone)
                closesocket(asking.second);
            return is_gone;
        });
        for (const auto & [name, local] : now)
        {
            if (m_asking.contains(name) || m_asking.size() + 3 >= FD_SETSIZE)
                continue;
            const SOCKET asking = newSocket(local);
            if (asking == INVALID_SOCKET)
                continue;
            setsockopt(asking, IPPROTO_IP, IP_MULTICAST_IF, reinterpret_cast<const char *>(&local), sizeof(local));
            m_asking[name] = asking;
            ip_mreq group{};
            group.imr_multiaddr = addressOf(SEARCH_GROUP, SEARCH_PORT).sin_addr;
            group.imr_interface = local;
            if (m_listener != INVALID_SOCKET)
                setsockopt(m_listener, IPPROTO_IP, IP_ADD_MEMBERSHIP, reinterpret_cast<const char *>(&group), sizeof(group));
        }
    }

    /// True when a camera has come or gone.
    static bool take(SOCKET one)
    {
        std::array<char, 8192> text;
        sockaddr_in from{};
        int size = sizeof(from);
        const int count = recvfrom(one, text.data(), int(text.size()), 0, reinterpret_cast<sockaddr *>(&from), &size);
        const std::string_view message(text.data(), size_t(std::max(count, 0)));
        if (message.starts_with("M-SEARCH") || !message.contains(CANON_SERVICE))
            return false;
        return message.contains("ssdp:byebye") ? knownCameras().saidGoodbye(textOf(from.sin_addr)) :
            knownCameras().answered(textOf(from.sin_addr));
    }

    std::map<std::string, SOCKET> m_asking; /// for each address of this computer
    SOCKET m_direct = INVALID_SOCKET;
    SOCKET m_listener = INVALID_SOCKET;
};

class NetworkWatch
{
public:
    explicit NetworkWatch(std::function<void()> changed) : m_changed(std::move(changed))
    {
        if (!startSockets())
            return;
        sockaddr_in self = addressOf("127.0.0.1", 0);
        int size = sizeof(self);
        m_wake = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (bind(m_wake, reinterpret_cast<const sockaddr *>(&self), sizeof(self)) != 0 ||
            getsockname(m_wake, reinterpret_cast<sockaddr *>(&self), &size) != 0 ||
            ::connect(m_wake, reinterpret_cast<const sockaddr *>(&self), sizeof(self)) != 0)
            return;
        m_thread = std::thread([this] { run(); });
        const std::lock_guard lock(s_mutex);
        s_watches.insert(this);
    }
    /// Waits for a call that runs.
    ~NetworkWatch()
    {
        {
            const std::lock_guard lock(s_mutex);
            s_watches.erase(this);
        }
        m_is_ending = true;
        wake();
        if (m_thread.joinable())
            m_thread.join();
        if (m_wake != INVALID_SOCKET)
            closesocket(m_wake);
    }
    NetworkWatch(const NetworkWatch &) = delete;
    NetworkWatch & operator=(const NetworkWatch &) = delete;

    /// False when nobody watches.
    static bool lookNow()
    {
        const std::lock_guard lock(s_mutex);
        for (NetworkWatch * watch : s_watches)
        {
            watch->m_is_wanted = true;
            watch->wake();
        }
        return !s_watches.empty();
    }
private:
    void wake()
    {
        ::send(m_wake, "w", 1, 0);
    }

    /// Asks for some time when somebody wants to know. Otherwise it only listens, which costs no energy.
    void run()
    {
        Search search;
        std::set<std::string> told;
        std::optional<steady_clock::time_point> next = steady_clock::now();
        for (int questions = QUESTIONS; !m_is_ending;)
        {
            if (m_is_wanted.exchange(false))
            {
                questions = QUESTIONS;
                next = next.value_or(steady_clock::now());
            }
            if (next && steady_clock::now() >= *next)
            {
                next.reset();
                if (questions > 0 || knownCameras().hasSilent())
                {
                    search.ask();
                    questions = std::max(questions - 1, 0);
                    next = steady_clock::now() + ANSWER_TIME;
                }
            }
            if (std::set<std::string> now = knownCameras().all(); now != told)
            {
                told = std::move(now);
                m_changed();
            }
            search.receive(next, m_wake);
            fd_set woken;
            FD_ZERO(&woken);
            FD_SET(m_wake, &woken);
            const timeval at_once{};
            std::array<char, 16> nothing;
            if (select(0, &woken, nullptr, nullptr, &at_once) > 0)
                recv(m_wake, nothing.data(), int(nothing.size()), 0);
        }
    }

    static inline std::mutex s_mutex;
    static inline std::set<NetworkWatch *> s_watches;

    std::function<void()> m_changed;
    std::atomic<bool> m_is_ending = false;
    std::atomic<bool> m_is_wanted = false;
    SOCKET m_wake = INVALID_SOCKET;
    std::thread m_thread;
};
}

std::vector<ImportPlace> listNetworkCameras()
{
    std::vector<ImportPlace> cameras;
    if (!startSockets())
        return cameras;
    if (!NetworkWatch::lookNow())
    {
        Search search;
        for (int i = 0; i < QUESTIONS && knownCameras().all().empty(); ++i)
        {
            search.ask();
            search.receive(steady_clock::now() + ANSWER_TIME);
        }
    }
    for (const std::string & address : knownCameras().all())
        cameras.push_back({CAMERA_NAME, std::string(ID_START) + address});
    return cameras;
}

std::chrono::seconds networkSearchTime()
{
    return QUESTIONS * ANSWER_TIME;
}

std::shared_ptr<void> watchNetworkCameras(std::function<void()> changed)
{
    return std::make_shared<NetworkWatch>(std::move(changed));
}

bool isNetworkCamera(const std::string & id)
{
    return id.starts_with(ID_START);
}

std::shared_ptr<CameraDevice> networkCamera(const std::string & id)
{
    return networkCamera(id.substr(std::min(id.size(), ID_START.size())), CAMERA_PORT);
}

std::shared_ptr<CameraDevice> networkCamera(const std::string & address, uint16_t port)
{
    return std::make_shared<NetworkCamera>(addressOf(address, port));
}
}
