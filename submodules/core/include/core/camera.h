#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include "core/import_source.h"

namespace core
{
/// The answer of a camera as the system gives it, on Windows an HRESULT.
using DeviceStatus = uint32_t;

constexpr bool hasFailed(DeviceStatus status)
{
    return (status & 0x80000000) != 0;
}

struct CameraObject
{
    std::string name;
    bool is_folder = false;
    uint64_t size = 0;
    /// On the clock of the camera.
    std::optional<std::chrono::local_seconds> created = {};
    std::optional<std::chrono::local_seconds> modified = {};
};

/// The calls to one camera on the cable. It can only read. Every call can hang. Except for cancel() only one comes at a time,
/// from any thread.
class CameraDevice
{
public:
    virtual ~CameraDevice() = default;

    virtual DeviceStatus open() = 0;
    /// The ids inside a folder, or the cards of the camera for an empty id.
    virtual DeviceStatus list(const std::string & folder, std::vector<std::string> & ids) = 0;
    virtual DeviceStatus describe(const std::string & id, CameraObject & object) = 0;
    /// Starts to read a file. A camera can send only one at a time.
    virtual DeviceStatus openFile(const std::string & id) = 0;
    /// The same for the small JPEG that the camera has for a file.
    virtual DeviceStatus openThumbnail(const std::string & id) = 0;
    /// Gives the next bytes, none at the end.
    virtual DeviceStatus read(std::span<char> data, size_t & count) = 0;
    /// Also when it was not read to its end.
    virtual void closeFile() = 0;
    /// Ends the call that runs. From any thread. It can hang too.
    virtual void cancel() = 0;
    /// See ImportSource. From any thread.
    virtual uint64_t signsOfLife() const { return 0; }
};

/// The name is the one for the user. The connection is opened with the first call and is not opened again: after the cable was
/// pulled out, every call gives Disconnected, and a new source is needed. Without the photos there are no thumbnails.
std::shared_ptr<ImportSource> openCameraSource(std::shared_ptr<CameraDevice> device, std::string name,
    std::shared_ptr<model::PhotoSource> photos = nullptr);
}
