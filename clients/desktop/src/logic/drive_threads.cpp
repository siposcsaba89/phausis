#include "logic/drive_threads.h"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <utility>

namespace desktop
{
struct DriveThreads::Drive
{
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<std::function<void()>> waiting;
    bool stop = false;

    void run()
    {
        std::unique_lock lock(mutex);
        for (;;)
        {
            changed.wait(lock, [this] { return stop || !waiting.empty(); });
            if (stop)
                return;
            std::function<void()> work = std::move(waiting.front());
            waiting.pop_front();
            lock.unlock();
            work();
            work = nullptr;
            lock.lock();
        }
    }
};

DriveThreads::~DriveThreads()
{
    for (const auto & [root, drive] : m_drives)
    {
        const std::lock_guard lock(drive->mutex);
        drive->stop = true;
        drive->waiting.clear();
        drive->changed.notify_all();
    }
}

void DriveThreads::run(const std::filesystem::path & path, std::function<void()> work)
{
    std::shared_ptr<Drive> & drive = m_drives[path.root_name()];
    if (!drive)
    {
        drive = std::make_shared<Drive>();
        std::thread([drive] { drive->run(); }).detach();
    }
    const std::lock_guard lock(drive->mutex);
    drive->waiting.push_back(std::move(work));
    drive->changed.notify_all();
}
}
