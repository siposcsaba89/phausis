#include <network_camera.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <future>
#include <map>
#include <mutex>
#include <set>
#include <string_view>
#include <utility>
#include <device_search.h>
#include <import_place_names.h>
#include <ptp_ip_camera.h>

namespace core
{
namespace
{
const char * const CANON_SERVICE = "urn:schemas-canon-com:service:ICPO-WFTEOSSystemService:1";
const char * const CAMERA_NAME = "Canon camera on Wi-Fi";
const char * const PROGRAM = "Phausis";
const std::string_view ID_START = "ptpip:";

std::array<char, 16> idOf(const std::string & computer)
{
    std::array<char, 16> id{};
    for (size_t half = 0; half < 2; ++half)
    {
        uint64_t hash = 0xCBF29CE484222325 + half;
        for (const char c : PROGRAM + computer)
            hash = (hash ^ uint8_t(c)) * 0x100000001B3;
        std::memcpy(id.data() + half * 8, &hash, 8);
    }
    return id;
}

class NetworkPlaces final : public ImportPlaces
{
public:
    NetworkPlaces(std::shared_ptr<ImportPlaces> others, const std::string & computer) : m_others(std::move(others)), m_computer(idOf(computer)) {}

    model::Result<std::vector<ImportPlace>> list() override
    {
        std::future<std::set<std::string>> search = std::async(std::launch::async, [this] { return m_search->find(); });
        auto places = m_others->list();
        const std::set<std::string> cameras = search.get();
        if (!places && !cameras.empty())
            places.emplace();
        if (!places)
            return places;
        for (const std::string & camera : cameras)
            places->push_back({.name = CAMERA_NAME, .camera = std::string(ID_START) + camera});
        makeNamesDifferent(*places);
        return places;
    }

    std::shared_ptr<void> watch(std::function<void()> changed) override
    {
        using Watches = std::pair<std::shared_ptr<void>, std::shared_ptr<void>>;
        return std::make_shared<Watches>(m_others->watch(changed), m_search->watch(changed));
    }

    std::shared_ptr<CameraDevice> open(const ImportPlace & place) override
    {
        if (!place.camera.starts_with(ID_START))
            return m_others->open(place);
        const std::string host = place.camera.substr(ID_START.size());
        return ptpIpCamera({.camera = net::Address::parse(host, PTP_IP_PORT).value_or(net::Address()),
            .computer_id = m_computer,
            .computer_name = PROGRAM,
            .memory = memoryOf(host),
            .on_connection = [search = m_search, host](bool is_connected) { is_connected ? search->startUse(host) : search->endUse(host); }});
    }

    std::chrono::seconds searchTime() const override { return std::max(m_others->searchTime(), DeviceSearch::time()); }
    bool canFind() const override { return true; }
    bool canFindAll() const override { return m_others->canFindAll(); }
    ImportPlace chosen(const std::filesystem::path & folder) const override { return m_others->chosen(folder); }
private:
    std::shared_ptr<CameraMemory> memoryOf(const std::string & host)
    {
        const std::lock_guard lock(m_mutex);
        std::shared_ptr<CameraMemory> & memory = m_memories[host];
        if (!memory)
            memory = std::make_shared<CameraMemory>();
        return memory;
    }

    const std::shared_ptr<ImportPlaces> m_others;
    const std::array<char, 16> m_computer;
    const std::shared_ptr<DeviceSearch> m_search = std::make_shared<DeviceSearch>(CANON_SERVICE);
    std::mutex m_mutex;
    std::map<std::string, std::shared_ptr<CameraMemory>> m_memories; /// for each address
};
}

std::shared_ptr<ImportPlaces> withNetworkCameras(std::shared_ptr<ImportPlaces> others, const std::string & computer)
{
    return std::make_shared<NetworkPlaces>(std::move(others), computer);
}
}
