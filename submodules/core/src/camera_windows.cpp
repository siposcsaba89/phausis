#include "camera_windows.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <objbase.h>
#include <PortableDeviceApi.h>
#include <PortableDevice.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <mutex>
#include <utility>

using Microsoft::WRL::ComPtr;

/// Nothing in this file may be able to change a camera. A test allows only the calls it knows.
namespace core
{
namespace
{
const DWORD IDS_AT_ONCE = 100;
/// The start of the ids of drives, which are in this list too.
const std::wstring_view DRIVE = L"WPDBUSENUM";
const double UNIX_START = 25569.0; /// as a DATE

std::string toUtf8(const wchar_t * text)
{
    const int size = text ? WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr) : 0;
    std::string result(size_t(std::max(size, 1)), '\0');
    if (size > 0)
        WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), size, nullptr, nullptr);
    result.pop_back();
    return result;
}

std::wstring toWide(const std::string & text)
{
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    std::wstring result(size_t(std::max(size, 1)), L'\0');
    if (size > 0)
        MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, result.data(), size);
    result.pop_back();
    return result;
}

/// Keeps COM ready for all threads until the end of the program.
HRESULT startCom()
{
    static const HRESULT result = [] {
        CO_MTA_USAGE_COOKIE cookie;
        return CoIncrementMTAUsage(&cookie);
    }();
    return result;
}

struct Variant : PROPVARIANT
{
    Variant() { PropVariantInit(this); }
    ~Variant() { PropVariantClear(this); }
    Variant(const Variant &) = delete;
    Variant & operator=(const Variant &) = delete;
};

std::string textOf(IPortableDeviceValues * values, REFPROPERTYKEY key)
{
    Variant value;
    return SUCCEEDED(values->GetValue(key, &value)) && value.vt == VT_LPWSTR ? toUtf8(value.pwszVal) : std::string();
}

std::optional<std::chrono::local_seconds> timeOf(IPortableDeviceValues * values, REFPROPERTYKEY key)
{
    Variant value;
    if (FAILED(values->GetValue(key, &value)) || value.vt != VT_DATE || !(value.date > 1.0) || value.date > 2'900'000.0)
        return std::nullopt;
    return std::chrono::local_seconds(std::chrono::seconds(std::llround((value.date - UNIX_START) * 86400.0)));
}

class WindowsCamera final : public CameraDevice
{
public:
    explicit WindowsCamera(std::wstring id) : m_id(std::move(id)) {}
    ~WindowsCamera() override
    {
        m_file.Reset();
        if (m_device)
            m_device->Close();
    }

    DeviceStatus open() override
    {
        ComPtr<IPortableDeviceValues> client;
        ComPtr<IPortableDevice> device;
        HRESULT result = startCom();
        if (SUCCEEDED(result))
            result = CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&client));
        if (SUCCEEDED(result))
            result = client->SetStringValue(WPD_CLIENT_NAME, L"PixelLight");
        for (const auto & [key, value] : {std::pair(&WPD_CLIENT_MAJOR_VERSION, DWORD(1)), {&WPD_CLIENT_MINOR_VERSION, 0},
                 {&WPD_CLIENT_REVISION, 0}, {&WPD_CLIENT_SECURITY_QUALITY_OF_SERVICE, SECURITY_IMPERSONATION},
                 {&WPD_CLIENT_DESIRED_ACCESS, GENERIC_READ}})
            if (SUCCEEDED(result))
                result = client->SetUnsignedIntegerValue(*key, value);
        if (SUCCEEDED(result))
            result = CoCreateInstance(CLSID_PortableDeviceFTM, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&device));
        if (SUCCEEDED(result))
        {
            const std::lock_guard lock(m_mutex);
            m_device = device;
        }
        if (SUCCEEDED(result))
            result = device->Open(m_id.c_str(), client.Get());
        if (SUCCEEDED(result))
            result = device->Content(&m_content);
        if (SUCCEEDED(result))
            result = m_content->Properties(&m_properties);
        if (SUCCEEDED(result))
            result = m_content->Transfer(&m_resources);
        if (SUCCEEDED(result))
            result = CoCreateInstance(CLSID_PortableDeviceKeyCollection, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m_keys));
        for (const PROPERTYKEY * key : {&WPD_OBJECT_NAME, &WPD_OBJECT_ORIGINAL_FILE_NAME, &WPD_OBJECT_SIZE, &WPD_OBJECT_DATE_CREATED,
                 &WPD_OBJECT_DATE_MODIFIED, &WPD_OBJECT_CONTENT_TYPE})
            if (SUCCEEDED(result))
                result = m_keys->Add(*key);
        return DeviceStatus(result);
    }

    DeviceStatus list(const std::string & folder, std::vector<std::string> & ids) override
    {
        ComPtr<IEnumPortableDeviceObjectIDs> found;
        HRESULT result = m_content->EnumObjects(0, idOf(folder).c_str(), nullptr, &found);
        while (result == S_OK)
        {
            std::array<LPWSTR, IDS_AT_ONCE> block{};
            DWORD count = 0;
            result = found->Next(DWORD(block.size()), block.data(), &count);
            for (LPWSTR id : block)
            {
                if (id)
                    ids.push_back(toUtf8(id));
                CoTaskMemFree(id);
            }
        }
        return DeviceStatus(result);
    }

    DeviceStatus describe(const std::string & id, CameraObject & object) override
    {
        ComPtr<IPortableDeviceValues> values;
        const HRESULT result = m_properties->GetValues(idOf(id).c_str(), m_keys.Get(), &values);
        if (FAILED(result))
            return DeviceStatus(result);
        object.name = textOf(values.Get(), WPD_OBJECT_ORIGINAL_FILE_NAME);
        if (object.name.empty())
            object.name = textOf(values.Get(), WPD_OBJECT_NAME);
        GUID type{};
        values->GetGuidValue(WPD_OBJECT_CONTENT_TYPE, &type);
        object.is_folder = type == WPD_CONTENT_TYPE_FOLDER || type == WPD_CONTENT_TYPE_FUNCTIONAL_OBJECT;
        ULONGLONG size = 0;
        values->GetUnsignedLargeIntegerValue(WPD_OBJECT_SIZE, &size);
        object.size = size;
        object.created = timeOf(values.Get(), WPD_OBJECT_DATE_CREATED);
        object.modified = timeOf(values.Get(), WPD_OBJECT_DATE_MODIFIED);
        return DeviceStatus(S_OK);
    }

    DeviceStatus openFile(const std::string & id) override
    {
        return openStream(id, WPD_RESOURCE_DEFAULT);
    }

    DeviceStatus openThumbnail(const std::string & id) override
    {
        return openStream(id, WPD_RESOURCE_THUMBNAIL);
    }

    DeviceStatus read(std::span<char> data, size_t & count) override
    {
        ULONG got = 0;
        const HRESULT result = m_file->Read(data.data(), ULONG(data.size()), &got);
        count = std::min<size_t>(got, data.size());
        return DeviceStatus(result);
    }

    void closeFile() override
    {
        ComPtr<IStream> file;
        const std::lock_guard lock(m_mutex);
        file.Swap(m_file);
    }

    void cancel() override
    {
        std::unique_lock lock(m_mutex);
        const ComPtr<IStream> file = m_file;
        const ComPtr<IPortableDevice> device = m_device;
        lock.unlock();
        ComPtr<IPortableDeviceDataStream> data;
        if (file && SUCCEEDED(file.As(&data)))
            data->Cancel();
        else if (device)
            device->Cancel();
    }
private:
    DeviceStatus openStream(const std::string & id, REFPROPERTYKEY resource)
    {
        ComPtr<IStream> file;
        DWORD best_size = 0;
        const HRESULT result = m_resources->GetStream(idOf(id).c_str(), resource, STGM_READ, &best_size, &file);
        const std::lock_guard lock(m_mutex);
        m_file = SUCCEEDED(result) ? file : nullptr;
        return DeviceStatus(SUCCEEDED(result) && !file ? E_POINTER : result);
    }

    static std::wstring idOf(const std::string & id)
    {
        return id.empty() ? std::wstring(WPD_DEVICE_OBJECT_ID) : toWide(id);
    }

    const std::wstring m_id;
    std::mutex m_mutex; /// for what cancel() uses
    ComPtr<IPortableDevice> m_device;
    ComPtr<IPortableDeviceContent> m_content;
    ComPtr<IPortableDeviceProperties> m_properties;
    ComPtr<IPortableDeviceResources> m_resources;
    ComPtr<IPortableDeviceKeyCollection> m_keys;
    ComPtr<IStream> m_file;
};

bool isDrive(std::wstring id)
{
    CharUpperBuffW(id.data(), DWORD(id.size()));
    return id.contains(DRIVE);
}
}

model::Result<std::vector<ImportPlace>> listCameras()
{
    ComPtr<IPortableDeviceManager> manager;
    DWORD count = 0;
    HRESULT result = startCom();
    if (SUCCEEDED(result))
        result = CoCreateInstance(CLSID_PortableDeviceManager, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&manager));
    if (SUCCEEDED(result))
        result = manager->RefreshDeviceList();
    if (SUCCEEDED(result))
        result = manager->GetDevices(nullptr, &count);
    std::vector<LPWSTR> ids(count);
    if (SUCCEEDED(result) && count > 0)
        result = manager->GetDevices(ids.data(), &count);
    if (FAILED(result))
        return std::unexpected(model::Error{model::ErrorCode::IoFailure,
            std::format("Windows does not tell which cameras are connected (system error {:08X})", DeviceStatus(result))});
    std::vector<ImportPlace> cameras;
    for (LPWSTR id : ids)
    {
        if (id && !isDrive(id))
        {
            std::wstring name(MAX_PATH, L'\0');
            DWORD size = DWORD(name.size());
            if (FAILED(manager->GetDeviceFriendlyName(id, name.data(), &size)) || !name[0])
            {
                size = DWORD(name.size());
                if (FAILED(manager->GetDeviceDescription(id, name.data(), &size)))
                    name[0] = L'\0';
            }
            cameras.push_back({name[0] ? toUtf8(name.c_str()) : "Camera", toUtf8(id)});
        }
        CoTaskMemFree(id);
    }
    return cameras;
}

std::shared_ptr<CameraDevice> cameraDevice(const std::string & id)
{
    return std::make_shared<WindowsCamera>(toWide(id));
}
}
