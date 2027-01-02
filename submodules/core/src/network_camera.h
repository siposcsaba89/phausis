#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <core/camera.h>
#include <core/import_places.h>

namespace core
{
/// Canon cameras that offer themselves to EOS Utility on the networks of this computer. Without opening them. While
/// somebody watches it gives at once those that are known and starts a search, otherwise it waits for the search.
std::vector<ImportPlace> listNetworkCameras();
std::chrono::seconds networkSearchTime();
/// Calls the function from another thread when such a camera has come or gone, until the result is destroyed.
std::shared_ptr<void> watchNetworkCameras(std::function<void()> changed);
bool isNetworkCamera(const std::string & id);
/// Speaks PTP/IP and uses only operations that read. The camera asks its owner once whether this computer may connect.
/// A call that was cancelled, and a large file that was not read to its end, cost the connection: the next call makes a new one.
std::shared_ptr<CameraDevice> networkCamera(const std::string & id);
std::shared_ptr<CameraDevice> networkCamera(const std::string & address, uint16_t port);
}
