#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include <core/camera.h>
#include <sockets.h>

namespace core
{
/// What a camera said about its files, by their numbers, because every question takes time on Wi-Fi. For several threads.
class CameraMemory
{
public:
    std::optional<CameraObject> find(uint32_t handle) const;
    void add(uint32_t handle, const CameraObject & object);
    void forget(uint32_t handle);
    void clear();
    /// A few, from the first to the last.
    std::vector<std::pair<uint32_t, CameraObject>> samples() const;
private:
    mutable std::mutex m_mutex;
    std::map<uint32_t, CameraObject> m_objects;
};

struct PtpIpOptions
{
    net::Address camera;
    /// The camera remembers whom its owner allowed, so both stay the same.
    std::array<char, 16> computer_id = {};
    std::string computer_name = {}; /// for its display, in ASCII
    /// Kept for the next device of the same camera. It notices when the card is another one.
    std::shared_ptr<CameraMemory> memory = std::make_shared<CameraMemory>();
    /// Called with true when a connection stands, and with false when it has ended.
    std::function<void(bool)> on_connection = {};
};

const uint16_t PTP_IP_PORT = 15740;

/// A camera that speaks PTP/IP, of any maker as long as it needs no operations of its own. It uses only operations that read.
/// A call that was cancelled, and a large file that was not read to its end, cost the connection: the next call makes a new one.
std::shared_ptr<CameraDevice> ptpIpCamera(PtpIpOptions options);
}
