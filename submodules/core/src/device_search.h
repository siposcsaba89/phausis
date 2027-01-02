#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <set>
#include <string>

namespace core
{
/// Devices of one kind on the networks of this computer, found with SSDP. It asks for some time when somebody wants to know, and
/// otherwise only listens, which costs no energy.
class DeviceSearch
{
public:
    /// What the devices call themselves, such as urn:schemas-upnp-org:device:MediaServer:1
    explicit DeviceSearch(std::string service);

    /// Starts to ask. While somebody watches it gives at once those that are known, otherwise it waits for the first one or the end.
    /// The devices are addresses such as 192.168.0.12
    std::set<std::string> find();
    /// How long it asks.
    static std::chrono::seconds time();
    /// Calls the function from another thread when a device has come or gone, until the result is destroyed.
    std::shared_ptr<void> watch(std::function<void()> changed);
    /// A device in use stays, because it has more to do than to answer questions. For each start there is one end. From any thread.
    void startUse(const std::string & device);
    void endUse(const std::string & device);
private:
    struct State;
    class Questioner;
    class Watch;

    std::shared_ptr<State> m_state;
};
}
