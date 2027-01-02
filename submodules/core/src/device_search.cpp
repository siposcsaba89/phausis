#include <device_search.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <format>
#include <initializer_list>
#include <map>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>
#include <sockets.h>

namespace core
{
namespace
{
using std::chrono::steady_clock;

const net::Address GROUP{0xEFFFFFFA, 1900}; /// 239.255.255.250
/// A device may wait so long with its answer. It is sent with the question.
const std::chrono::seconds ANSWER_TIME{1};
/// A Canon EOS 77D heard 4 of 10 questions to the group, and its answers took up to 5 s.
const int QUESTIONS = 10;

class KnownDevices
{
public:
    /// True when it is new.
    bool answered(const std::string & device)
    {
        const std::lock_guard lock(m_mutex);
        return m_unanswered.insert_or_assign(device, 0).second;
    }
    /// True when it was known.
    bool saidGoodbye(const std::string & device)
    {
        const std::lock_guard lock(m_mutex);
        return !m_used.contains(device) && m_unanswered.erase(device) > 0;
    }
    /// Forgets those that were silent for too long and gives the others.
    std::set<std::string> startQuestion()
    {
        const std::lock_guard lock(m_mutex);
        for (auto & [device, count] : m_unanswered)
            count = m_used.contains(device) ? 0 : count + 1;
        std::erase_if(m_unanswered, [](const auto & device) { return device.second > QUESTIONS; });
        return devices();
    }
    bool hasSilent() const
    {
        const std::lock_guard lock(m_mutex);
        return std::ranges::any_of(m_unanswered, [](const auto & device) { return device.second > 0; });
    }
    std::set<std::string> all() const
    {
        const std::lock_guard lock(m_mutex);
        return devices();
    }
    void startUse(const std::string & device)
    {
        const std::lock_guard lock(m_mutex);
        m_used.insert(device);
    }
    void endUse(const std::string & device)
    {
        const std::lock_guard lock(m_mutex);
        if (const auto found = m_used.find(device); found != m_used.end())
            m_used.erase(found);
    }
private:
    std::set<std::string> devices() const
    {
        std::set<std::string> result;
        for (const auto & [device, count] : m_unanswered)
            result.insert(device);
        return result;
    }

    mutable std::mutex m_mutex;
    std::map<std::string, int> m_unanswered; /// questions since the last answer
    std::multiset<std::string> m_used;
};
}

struct DeviceSearch::State
{
    const std::string service;
    KnownDevices known = {};
    std::mutex mutex = {}; /// of the watches
    std::set<Watch *> watches = {};
};

class DeviceSearch::Questioner
{
public:
    explicit Questioner(State & state) : m_state(state) {}

    void ask()
    {
        followNetworks();
        const std::string question = std::format("M-SEARCH * HTTP/1.1\r\nHOST: {}:{}\r\nMAN: \"ssdp:discover\"\r\nMX: {}\r\nST: {}\r\n\r\n",
            GROUP.hostText(), GROUP.port, ANSWER_TIME.count(), m_state.service);
        for (auto & [local, asking] : m_asking)
            asking.send(question, GROUP);
        // Asked directly, a device answers reliably. A question to the group often gets lost on Wi-Fi.
        std::set<std::string> others = m_state.known.startQuestion();
        for (const net::Address & neighbour : net::neighbours())
            others.insert(neighbour.hostText());
        for (const std::string & device : others)
            if (const auto address = net::Address::parse(device, GROUP.port))
                m_direct.send(question, *address);
    }

    /// Waits for answers until the time has come, a device has come or gone, or the other socket has a message.
    void receive(std::optional<steady_clock::time_point> end, const net::UdpSocket * other = nullptr)
    {
        std::vector<const net::UdpSocket *> sockets;
        for (const net::UdpSocket * one : std::initializer_list<const net::UdpSocket *>{other, &m_direct, &m_listener})
            if (one && *one)
                sockets.push_back(one);
        for (const auto & [local, asking] : m_asking)
            sockets.push_back(&asking);
        for (;;)
        {
            std::optional<std::chrono::microseconds> left;
            if (end)
                left = std::chrono::duration_cast<std::chrono::microseconds>(*end - steady_clock::now());
            if (!net::waitFor(sockets, left))
                return std::this_thread::sleep_until(end.value_or(steady_clock::now() + ANSWER_TIME));
            bool has_changed = take(m_direct);
            has_changed |= take(m_listener);
            for (auto & [local, asking] : m_asking)
                has_changed |= take(asking);
            if (has_changed || (other && net::waitFor({&other, 1}, std::chrono::microseconds(0))) || (end && steady_clock::now() >= *end))
                return;
        }
    }
private:
    /// An answer can come seconds late, so the sockets stay open for as long as the computer has the address.
    void followNetworks()
    {
        const std::vector<net::Address> now = net::localAddresses();
        std::erase_if(m_asking, [&](const auto & asking) { return !std::ranges::contains(now, asking.first.host, &net::Address::host); });
        for (const net::Address & found : now)
        {
            const net::Address local{found.host};
            if (m_asking.contains(local) || m_asking.size() + 3 >= net::MOST_WAITED_FOR)
                continue;
            net::UdpSocket asking(local);
            if (!asking)
                continue;
            asking.sendGroupsTo(local);
            m_listener.join(GROUP, local);
            m_asking.emplace(local, std::move(asking));
        }
    }

    /// One message. True when a device has come or gone.
    bool take(net::UdpSocket & socket)
    {
        std::array<char, 8192> text;
        const auto message = socket.receive(text);
        const std::string_view content(text.data(), message ? message->size : 0);
        if (content.starts_with("M-SEARCH") || !content.contains(m_state.service))
            return false;
        const std::string device = message->from.hostText();
        return content.contains("ssdp:byebye") ? m_state.known.saidGoodbye(device) : m_state.known.answered(device);
    }

    State & m_state;
    std::map<net::Address, net::UdpSocket> m_asking; /// for each address of this computer
    net::UdpSocket m_direct{net::Address()};
    net::UdpSocket m_listener{net::Address{0, GROUP.port}, true};
};

class DeviceSearch::Watch
{
public:
    Watch(std::shared_ptr<State> state, std::function<void()> changed) : m_state(std::move(state)), m_changed(std::move(changed))
    {
        if (!m_wake)
            return;
        m_thread = std::thread([this] { run(); });
        const std::lock_guard lock(m_state->mutex);
        m_state->watches.insert(this);
    }
    /// Waits for a call that runs.
    ~Watch()
    {
        {
            const std::lock_guard lock(m_state->mutex);
            m_state->watches.erase(this);
        }
        m_is_ending = true;
        wake();
        if (m_thread.joinable())
            m_thread.join();
    }
    Watch(const Watch &) = delete;
    Watch & operator=(const Watch &) = delete;

    void lookNow()
    {
        m_is_wanted = true;
        wake();
    }
private:
    void wake()
    {
        if (m_wake)
            net::UdpSocket(net::THIS_COMPUTER).send("w", m_wake.address());
    }

    void run()
    {
        Questioner questioner(*m_state);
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
                if (questions > 0 || m_state->known.hasSilent())
                {
                    questioner.ask();
                    questions = std::max(questions - 1, 0);
                    next = steady_clock::now() + ANSWER_TIME;
                }
            }
            if (std::set<std::string> now = m_state->known.all(); now != told)
            {
                told = std::move(now);
                m_changed();
            }
            questioner.receive(next, &m_wake);
            std::array<char, 16> nothing;
            while (m_wake.receive(nothing))
                ;
        }
    }

    const std::shared_ptr<State> m_state;
    const std::function<void()> m_changed;
    std::atomic<bool> m_is_ending = false;
    std::atomic<bool> m_is_wanted = false;
    net::UdpSocket m_wake{net::THIS_COMPUTER};
    std::thread m_thread;
};

DeviceSearch::DeviceSearch(std::string service) : m_state(new State{.service = std::move(service)}) {}

std::set<std::string> DeviceSearch::find()
{
    {
        const std::lock_guard lock(m_state->mutex);
        for (Watch * watch : m_state->watches)
            watch->lookNow();
        if (!m_state->watches.empty())
            return m_state->known.all();
    }
    Questioner questioner(*m_state);
    for (int i = 0; i < QUESTIONS && m_state->known.all().empty(); ++i)
    {
        questioner.ask();
        questioner.receive(steady_clock::now() + ANSWER_TIME);
    }
    return m_state->known.all();
}

std::chrono::seconds DeviceSearch::time()
{
    return QUESTIONS * ANSWER_TIME;
}

std::shared_ptr<void> DeviceSearch::watch(std::function<void()> changed)
{
    return std::make_shared<Watch>(m_state, std::move(changed));
}

void DeviceSearch::startUse(const std::string & device)
{
    m_state->known.startUse(device);
}

void DeviceSearch::endUse(const std::string & device)
{
    m_state->known.endUse(device);
}
}
