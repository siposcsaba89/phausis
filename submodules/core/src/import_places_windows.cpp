#include "core/import_places.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <cfgmgr32.h>
#include <format>
#include <future>
#include <network_camera.h>
#include <system_error>
#include <utility>
#include "camera_windows.h"
#include "core/file_system.h"
#include "import_place_names.h"
#include <model/append.h>

namespace fs = std::filesystem;

namespace core
{
namespace
{
/// Cameras, and also cards as soon as Windows can read them.
const GUID PORTABLE_DEVICES = {0x6AC27878, 0xA6FA, 0x4155, {0xBA, 0x85, 0xF9, 0x8F, 0x49, 0x1D, 0x4F, 0x33}};

std::string labelOf(const fs::path & drive)
{
    wchar_t label[MAX_PATH + 1] = {};
    GetVolumeInformationW(drive.c_str(), label, MAX_PATH + 1, nullptr, nullptr, nullptr, nullptr, 0);
    const std::string letter = toUtf8(drive.root_name());
    try
    {
        return label[0] ? std::format("{} ({})", toUtf8(label), letter) : letter;
    }
    catch (const std::system_error &) // the label is no text
    {
        return letter;
    }
}

std::vector<ImportPlace> listCards()
{
    std::vector<ImportPlace> cards;
    DWORD old_mode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, &old_mode); // no message box about an empty drive
    const DWORD letters = GetLogicalDrives();
    for (int i = 0; i < 26; ++i)
    {
        const fs::path drive = std::string{char('A' + i), ':', '\\'};
        if (!(letters & 1u << i) || GetDriveTypeW(drive.c_str()) != DRIVE_REMOVABLE)
            continue;
        const DWORD attributes = GetFileAttributesW((drive / "DCIM").c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && attributes & FILE_ATTRIBUTE_DIRECTORY)
            cards.push_back({labelOf(drive), {}, drive});
    }
    SetThreadErrorMode(old_mode, nullptr);
    return cards;
}

class Watch
{
public:
    explicit Watch(std::function<void()> changed) : m_changed(std::move(changed))
    {
        CM_NOTIFY_FILTER filter{.cbSize = sizeof(filter), .FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE};
        filter.u.DeviceInterface.ClassGuid = PORTABLE_DEVICES;
        if (CM_Register_Notification(&filter, this, notice, &m_handle) != CR_SUCCESS)
            m_handle = nullptr;
    }
    /// Waits for a call that runs.
    ~Watch()
    {
        if (m_handle)
            CM_Unregister_Notification(m_handle);
    }
    Watch(const Watch &) = delete;
    Watch & operator=(const Watch &) = delete;
private:
    static DWORD CALLBACK notice(HCMNOTIFICATION, void * self, CM_NOTIFY_ACTION, CM_NOTIFY_EVENT_DATA *, DWORD)
    {
        static_cast<Watch *>(self)->m_changed();
        return ERROR_SUCCESS;
    }

    std::function<void()> m_changed;
    HCMNOTIFICATION m_handle = nullptr;
};

class WindowsPlaces final : public ImportPlaces
{
public:
    model::Result<std::vector<ImportPlace>> list() override
    {
        std::future<std::vector<ImportPlace>> search = std::async(std::launch::async, listNetworkCameras);
        auto places = listCameras();
        std::vector<ImportPlace> cards = listCards();
        std::vector<ImportPlace> on_network = search.get();
        if (!places && !(cards.empty() && on_network.empty()))
            places.emplace();
        if (!places)
            return places;
        model::append(*places, std::move(on_network));
        model::append(*places, std::move(cards));
        makeNamesDifferent(*places);
        return places;
    }

    std::shared_ptr<void> watch(std::function<void()> changed) override
    {
        return std::make_shared<Watches>(std::move(changed));
    }

    std::shared_ptr<CameraDevice> open(const ImportPlace & camera) override
    {
        return isNetworkCamera(camera.camera) ? networkCamera(camera.camera) : cameraDevice(camera.camera);
    }

    std::chrono::seconds searchTime() const override { return networkSearchTime(); }
private:
    struct Watches
    {
        explicit Watches(std::function<void()> changed) : on_cable(changed), on_network(watchNetworkCameras(changed)) {}

        Watch on_cable;
        std::shared_ptr<void> on_network;
    };
};
}

std::shared_ptr<ImportPlaces> systemImportPlaces()
{
    return std::make_shared<WindowsPlaces>();
}
}
