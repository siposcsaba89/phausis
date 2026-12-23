#pragma once

#include <filesystem>
#include <memory>
#include <string_view>
#include <core/file_system.h>
#include <model/error.h>

namespace common
{
inline constexpr std::string_view ALREADY_RUNNING = "PixelLight is already running in another process";

/// Held by the only process of this user that may read and change edits. It ends with the process, also after a crash.
class DataLock
{
public:
    /// Gives AccessDenied with ALREADY_RUNNING while another process holds it.
    static model::Result<DataLock> take(const std::filesystem::path & folder = core::applicationDataFolder(),
        const char * file_name = "pixellight.lock");
private:
    explicit DataLock(std::shared_ptr<void> file);

    std::shared_ptr<void> m_file;
};
}
