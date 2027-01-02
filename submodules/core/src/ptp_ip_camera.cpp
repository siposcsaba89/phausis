#include <ptp_ip_camera.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstring>
#include <format>
#include <initializer_list>
#include <span>
#include <string_view>
#include <thread>

/// Nothing in this file may be able to change a camera. A test allows only the operations it knows.
namespace core
{
namespace
{
using std::chrono::steady_clock;

/// A new connection to a Canon EOS 77D took up to 7 s.
const std::chrono::seconds RECONNECT_TIME{10};
const std::chrono::milliseconds RECONNECT_PAUSE{500};
/// Reading so much to its end takes less time than a new connection, at the 1.9 MB/s of the 77D.
const uint64_t LARGEST_REST = 4 << 20;
const size_t LARGEST_ANSWER = 16 << 20;
const size_t SAMPLES = 8;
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

/// Half of a pair that lost its other half becomes U+FFFD.
std::string toUtf8(std::u16string_view text)
{
    std::string result;
    for (size_t i = 0; i < text.size(); ++i)
    {
        uint32_t code = text[i];
        const bool is_first = code >= 0xD800 && code < 0xDC00, is_second = code >= 0xDC00 && code < 0xE000;
        if (is_first && i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] < 0xE000)
            code = 0x10000 + ((code - 0xD800) << 10) + (text[++i] - 0xDC00);
        else if (is_first || is_second)
            code = 0xFFFD;
        if (code < 0x80)
            result += char(code);
        else if (code < 0x800)
            result += {char(0xC0 | code >> 6), char(0x80 | (code & 0x3F))};
        else if (code < 0x10000)
            result += {char(0xE0 | code >> 12), char(0x80 | (code >> 6 & 0x3F)), char(0x80 | (code & 0x3F))};
        else
            result += {char(0xF0 | code >> 18), char(0x80 | (code >> 12 & 0x3F)), char(0x80 | (code >> 6 & 0x3F)), char(0x80 | (code & 0x3F))};
    }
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
        std::u16string wide(count, u'\0');
        std::memcpy(wide.data(), m_data.data(), count * 2);
        m_data.remove_prefix(count * 2);
        wide.resize(std::min(wide.find(u'\0'), wide.size()));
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

struct Head
{
    uint32_t length = 0;
    uint32_t type = 0;
};

bool sendPacket(net::TcpConnection & connection, Packet type, const std::string & body)
{
    std::string packet;
    put(packet, uint32_t(body.size() + sizeof(Head)));
    put(packet, uint32_t(type));
    return connection.send(packet + body);
}

bool readHead(net::TcpConnection & connection, Head & head)
{
    std::array<char, sizeof(Head)> bytes;
    if (!connection.receive(bytes))
        return false;
    std::memcpy(&head, bytes.data(), sizeof(Head));
    return head.length >= sizeof(Head);
}

bool readBody(net::TcpConnection & connection, const Head & head, std::string & body)
{
    const size_t size = head.length - sizeof(Head);
    if (size > LARGEST_ANSWER)
        return false;
    body.resize(size);
    return connection.receive(body);
}

class PtpIpCamera final : public CameraDevice
{
public:
    explicit PtpIpCamera(PtpIpOptions options) : m_options(std::move(options)) {}
    ~PtpIpCamera() override
    {
        std::string nothing;
        if (m_was_open && !m_needs_connection && !m_has_rest && !m_is_cancelled)
            run(CLOSE_SESSION, {}, nothing);
        setConnected(false);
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
        if (const auto remembered = m_options.memory->find(*place->object))
        {
            object = *remembered;
            return OK;
        }
        const DeviceStatus status = describeObject(*place->object, object);
        if (!hasFailed(status))
            m_options.memory->add(*place->object, object);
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
        for (const auto & [handle, old] : m_options.memory->samples())
        {
            CameraObject now;
            const DeviceStatus status = describeObject(handle, now);
            if (hasFailed(status) && (m_needs_connection || status == BUSY))
                return status;
            if (hasFailed(status))
            {
                m_options.memory->forget(handle);
                continue;
            }
            is_same_card = now.name == old.name && now.size == old.size && now.created == old.created;
            if (!is_same_card)
                break;
        }
        if (!is_same_card)
            m_options.memory->clear();
        m_has_checked = true;
        return OK;
    }

    DeviceStatus connect()
    {
        setConnected(false);
        m_has_checked = false;
        m_needs_connection = true;
        m_has_rest = false;
        m_is_reading = false;
        // The camera takes no new connection while it has the old one.
        m_events.close();
        if (!m_command.open(m_options.camera, m_is_cancelled))
            return lost();
        std::string hello(m_options.computer_id.begin(), m_options.computer_id.end());
        for (const char c : m_options.computer_name)
            put(hello, char16_t(c));
        put(hello, u'\0');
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
        if (!m_events.open(m_options.camera, m_is_cancelled) || !sendPacket(m_events, INIT_EVENT, body.substr(0, sizeof(uint32_t))) ||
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
            setConnected(true);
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
        if (const auto remembered = m_options.memory->find(*place->object);
            operation == GET_OBJECT && remembered && m_left != UINT64_MAX && m_left != remembered->size)
            m_options.memory->clear();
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
        setConnected(false);
        return m_is_cancelled ? CANCELLED : NOT_CONNECTED;
    }

    /// The camera and this side do not agree any more about where an answer ends.
    DeviceStatus broken()
    {
        m_needs_connection = true;
        return BAD_ANSWER;
    }

    void setConnected(bool is_connected)
    {
        if (std::exchange(m_is_connected, is_connected) != is_connected && m_options.on_connection)
            m_options.on_connection(is_connected);
    }

    const PtpIpOptions m_options;
    bool m_is_connected = false; /// as the other side was told
    bool m_has_checked = false; /// that what is remembered is about this card
    net::TcpConnection m_command;
    net::TcpConnection m_events;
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
}

std::optional<CameraObject> CameraMemory::find(uint32_t handle) const
{
    const std::lock_guard lock(m_mutex);
    const auto found = m_objects.find(handle);
    return found == m_objects.end() ? std::nullopt : std::optional(found->second);
}

void CameraMemory::add(uint32_t handle, const CameraObject & object)
{
    const std::lock_guard lock(m_mutex);
    m_objects[handle] = object;
}

void CameraMemory::forget(uint32_t handle)
{
    const std::lock_guard lock(m_mutex);
    m_objects.erase(handle);
}

void CameraMemory::clear()
{
    const std::lock_guard lock(m_mutex);
    m_objects.clear();
}

std::vector<std::pair<uint32_t, CameraObject>> CameraMemory::samples() const
{
    const std::lock_guard lock(m_mutex);
    const std::vector<std::pair<uint32_t, CameraObject>> all(m_objects.begin(), m_objects.end());
    std::vector<std::pair<uint32_t, CameraObject>> result;
    const size_t count = std::min(all.size(), SAMPLES);
    for (size_t i = 0; i < count; ++i)
        result.push_back(all[count == 1 ? 0 : i * (all.size() - 1) / (count - 1)]);
    return result;
}

std::shared_ptr<CameraDevice> ptpIpCamera(PtpIpOptions options)
{
    return std::make_shared<PtpIpCamera>(std::move(options));
}
}
