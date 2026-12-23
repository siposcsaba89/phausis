#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <memory>

namespace desktop
{
/// One thread for each drive that is used, because a drive that sleeps or is not connected can block for a minute. Nobody
/// waits for them, also not at the end. So the work must own everything it uses. Belongs to the main thread.
class DriveThreads
{
public:
    DriveThreads() = default;
    ~DriveThreads();
    DriveThreads(const DriveThreads &) = delete;
    DriveThreads & operator=(const DriveThreads &) = delete;

    /// Work for the same drive runs in this order. The path only tells the drive.
    void run(const std::filesystem::path & path, std::function<void()> work);
private:
    struct Drive;

    std::map<std::filesystem::path, std::shared_ptr<Drive>> m_drives;
};
}
