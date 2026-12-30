#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include <core/import_places.h>
#include <core/local_time.h>

/// Answers like a Canon EOS on the cable. Also for the checks of the window, so it does not need GoogleTest.
class SimulatedCamera : public core::CameraDevice
{
public:
    enum Status : core::DeviceStatus
    {
        OK = 0,
        CABLE_PULLED = 0x8007001F,
        NOT_OPEN = 0x802A0002,
        BUSY = 0x800700AA,
        ABORTED = 0x800703E3,
        NO_RESOURCE = 0x80070490
    };

    /// The path is relative and begins with the name of the card.
    void add(const std::filesystem::path & path, std::string content, std::chrono::local_seconds created)
    {
        core::CameraObject & file = object(path);
        file.is_folder = false;
        file.size = content.size();
        file.created = created;
        file.modified = created + std::chrono::seconds(1);
        contents[path.generic_string()] = std::move(content);
    }
    /// The files stay on the disk and are read when they are asked for.
    void addFolder(const std::filesystem::path & folder)
    {
        for (const auto & entry : std::filesystem::recursive_directory_iterator(folder))
            if (entry.is_regular_file())
            {
                const std::filesystem::path path = entry.path().lexically_relative(folder);
                add(path, {}, core::toLocalTime(core::toSystemTime(entry.last_write_time())).value());
                object(path).size = entry.file_size();
                contents.erase(path.generic_string());
                on_disk[path.generic_string()] = entry.path();
            }
    }

    core::DeviceStatus open() override
    {
        ++opened;
        return answer();
    }
    core::DeviceStatus list(const std::string & folder, std::vector<std::string> & ids) override
    {
        const core::DeviceStatus status = answer();
        for (int i = 0; i < loading_steps; ++i, ++m_signs)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (status == OK)
            for (const auto & [id, item] : objects)
                if (std::filesystem::path(id).parent_path().generic_string() == folder)
                    ids.push_back(id);
        return status;
    }
    core::DeviceStatus describe(const std::string & id, core::CameraObject & found) override
    {
        const core::DeviceStatus status = answer();
        if (status == OK && !id.empty())
            found = objects.at(id);
        std::this_thread::sleep_for(describe_time);
        return status;
    }
    core::DeviceStatus openFile(const std::string & id) override
    {
        const core::DeviceStatus status = answer();
        if (status != OK)
            return status;
        if (m_is_file_open)
            return BUSY;
        m_is_file_open = true;
        m_file = id;
        m_position = 0;
        if (const auto file = on_disk.find(id); file != on_disk.end())
        {
            std::ifstream stream(file->second, std::ios::binary);
            m_data.assign(std::istreambuf_iterator<char>(stream), {});
        }
        else
            m_data = contents.at(id);
        return OK;
    }
    core::DeviceStatus openThumbnail(const std::string & id) override
    {
        const core::DeviceStatus status = answer();
        if (status != OK)
            return status;
        if (m_is_file_open)
            return BUSY;
        const auto file = on_disk.find(id);
        m_data = thumbnail_of ? thumbnail_of(file == on_disk.end() ? std::filesystem::path(id) : file->second) : std::string();
        if (m_data.empty())
            return NO_RESOURCE;
        {
            const std::lock_guard lock(m_mutex);
            m_thumbnails.push_back(id);
        }
        std::this_thread::sleep_for(thumbnail_time);
        m_is_file_open = true;
        m_file = id;
        m_position = 0;
        return OK;
    }
    /// Those that were asked for.
    std::vector<std::string> thumbnails() const
    {
        const std::lock_guard lock(m_mutex);
        return m_thumbnails;
    }
    core::DeviceStatus read(std::span<char> data, size_t & count) override
    {
        if (before_read)
            before_read(m_file, m_position);
        const core::DeviceStatus status = answer();
        if (status != OK)
            return status;
        const size_t end = short_file == m_file ? m_data.size() / 2 : m_data.size();
        count = std::min({data.size(), block, end - std::min(end, m_position)});
        std::copy_n(m_data.begin() + ptrdiff_t(m_position), count, data.begin());
        m_position += count;
        std::this_thread::sleep_for(read_time);
        return OK;
    }
    void closeFile() override
    {
        m_is_file_open = false;
    }
    void cancel() override
    {
        ++cancelled;
        m_is_cancelled = true;
    }

    uint64_t signsOfLife() const override { return m_signs; }

    std::map<std::string, core::CameraObject> objects;
    std::map<std::string, std::string> contents;
    std::map<std::string, std::filesystem::path> on_disk;
    std::function<void(const std::string & id, size_t position)> before_read;
    std::function<std::string(const std::filesystem::path & file)> thumbnail_of; /// a JPEG
    std::string short_file; /// gives only half of what it has
    size_t block = 256 << 10;
    std::chrono::microseconds describe_time{0}; /// for each file
    std::chrono::microseconds read_time{0}; /// for each block
    std::chrono::microseconds thumbnail_time{0};
    std::atomic<bool> is_pulled = false;
    std::atomic<bool> hangs = false; /// until cancel()
    std::atomic<int> busy = 0; /// so many calls give BUSY
    std::atomic<int> opened = 0;
    std::atomic<int> cancelled = 0;
    int loading_steps = 0; /// for each folder, with a sign of life after each
private:
    std::atomic<uint64_t> m_signs = 0;
    core::CameraObject & object(const std::filesystem::path & path)
    {
        if (path.has_parent_path())
            object(path.parent_path()).is_folder = true;
        core::CameraObject & result = objects[path.generic_string()];
        result.name = path.filename().string();
        return result;
    }

    /// A cancel ends only a call that is running, as on a real camera.
    core::DeviceStatus answer()
    {
        m_is_cancelled = false;
        while (hangs)
        {
            if (m_is_cancelled.exchange(false))
                return ABORTED;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if (is_pulled)
            return m_saw_pull.exchange(true) ? NOT_OPEN : CABLE_PULLED;
        if (busy > 0)
        {
            --busy;
            return BUSY;
        }
        return OK;
    }

    std::string m_file, m_data;
    size_t m_position = 0;
    mutable std::mutex m_mutex;
    std::vector<std::string> m_thumbnails;
    bool m_is_file_open = false;
    std::atomic<bool> m_is_cancelled = false, m_saw_pull = false;
};

class SimulatedPlaces : public core::ImportPlaces
{
public:
    model::Result<std::vector<core::ImportPlace>> list() override
    {
        const std::lock_guard lock(m_mutex);
        return m_places;
    }
    std::shared_ptr<void> watch(std::function<void()> changed) override
    {
        const std::lock_guard lock(m_mutex);
        m_changed = std::move(changed);
        return std::shared_ptr<void>(this, [this](void *) {
            const std::lock_guard again(m_mutex);
            m_changed = nullptr;
        });
    }
    std::shared_ptr<core::CameraDevice> open(const core::ImportPlace & place) override
    {
        const std::lock_guard lock(m_mutex);
        return m_cameras.at(place.camera);
    }

    void connect(const std::string & name, std::shared_ptr<SimulatedCamera> camera)
    {
        {
            const std::lock_guard lock(m_mutex);
            m_places.push_back({name, "id of " + name});
            m_cameras["id of " + name] = std::move(camera);
        }
        tell();
    }
    void disconnect(const std::string & name)
    {
        {
            const std::lock_guard lock(m_mutex);
            std::erase_if(m_places, [&](const core::ImportPlace & place) { return place.name == name; });
        }
        tell();
    }
private:
    void tell()
    {
        const std::lock_guard lock(m_mutex);
        if (m_changed)
            m_changed();
    }

    std::mutex m_mutex;
    std::vector<core::ImportPlace> m_places;
    std::map<std::string, std::shared_ptr<SimulatedCamera>> m_cameras;
    std::function<void()> m_changed;
};
