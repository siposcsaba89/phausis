#include "recycle_bin.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <shellapi.h>
#include <ShlObj.h>
#include <ShObjIdl.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <string>
#include <system_error>
#include "core/file_system.h"

namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;

namespace core
{
namespace
{
const wchar_t * const BIN_SETTINGS = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\BitBucket";
const wchar_t * const POLICIES = L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer";
const uint64_t MEGABYTE = 1 << 20;
const uint64_t SMALLEST_USUAL_SHARE = 20; /// Windows gives a bin without settings at least a 20th of the drive

std::unexpected<model::Error> refuse(const fs::path & file, const std::string & reason)
{
    return std::unexpected(model::Error{model::ErrorCode::Unsupported,
        std::format("{} stays where it is, because {}", toUtf8(file), reason)});
}

std::optional<DWORD> readSetting(HKEY root, const std::wstring & key, const wchar_t * name)
{
    DWORD value = 0, size = sizeof(value);
    if (RegGetValueW(root, key.c_str(), name, RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
        return std::nullopt;
    return value;
}

struct FileKey
{
    FILE_ID_INFO id = {};
    bool is_known = false;

    explicit FileKey(const fs::path & file)
    {
        const HANDLE handle = CreateFileW(file.c_str(), FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
            return;
        is_known = GetFileInformationByHandleEx(handle, FileIdInfo, &id, sizeof(id));
        CloseHandle(handle);
    }

    bool isSameFile(const FileKey & other) const
    {
        return is_known && other.is_known && id.VolumeSerialNumber == other.id.VolumeSerialNumber &&
            std::memcmp(&id.FileId, &other.id.FileId, sizeof(id.FileId)) == 0;
    }
};

/// Takes one of two names from a file, also from a write-protected one, whose protection stays.
bool removeSecondName(const fs::path & name)
{
    const HANDLE handle = CreateFileW(name.c_str(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        return false;
    BY_HANDLE_FILE_INFORMATION info;
    FILE_DISPOSITION_INFO_EX remove{FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS |
        FILE_DISPOSITION_FLAG_IGNORE_READONLY_ATTRIBUTE};
    const bool ok = GetFileInformationByHandle(handle, &info) && info.nNumberOfLinks > 1 &&
        SetFileInformationByHandle(handle, FileDispositionInfoEx, &remove, sizeof(remove));
    CloseHandle(handle);
    return ok;
}

class ComThread
{
public:
    ComThread() : m_result(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)) {}
    ~ComThread()
    {
        if (isReady())
            CoUninitialize();
    }
    ComThread(const ComThread &) = delete;
    ComThread & operator=(const ComThread &) = delete;

    bool isReady() const { return SUCCEEDED(m_result); }
private:
    HRESULT m_result;
};

/// Stops when Windows is about to delete instead of recycling, and learns the new name in the bin. It lives on the stack
/// longer than the operation, so nobody counts its references.
class OnlyRecycle : public IFileOperationProgressSink
{
public:
    fs::path in_bin;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void ** result) override
    {
        const bool known = id == IID_IUnknown || id == IID_IFileOperationProgressSink;
        *result = known ? this : nullptr;
        return known ? S_OK : E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }

    HRESULT STDMETHODCALLTYPE PreDeleteItem(DWORD flags, IShellItem *) override
    {
        return flags & TSF_DELETE_RECYCLE_IF_POSSIBLE ? S_OK : E_ABORT;
    }
    HRESULT STDMETHODCALLTYPE PostDeleteItem(DWORD, IShellItem *, HRESULT result, IShellItem * created) override
    {
        PWSTR path = nullptr;
        if (SUCCEEDED(result) && created && SUCCEEDED(created->GetDisplayName(SIGDN_FILESYSPATH, &path)))
        {
            in_bin = path;
            CoTaskMemFree(path);
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE StartOperations() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE FinishOperations(HRESULT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreRenameItem(DWORD, IShellItem *, LPCWSTR) override { return E_ABORT; }
    HRESULT STDMETHODCALLTYPE PostRenameItem(DWORD, IShellItem *, LPCWSTR, HRESULT, IShellItem *) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreMoveItem(DWORD, IShellItem *, IShellItem *, LPCWSTR) override { return E_ABORT; }
    HRESULT STDMETHODCALLTYPE PostMoveItem(DWORD, IShellItem *, IShellItem *, LPCWSTR, HRESULT, IShellItem *) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreCopyItem(DWORD, IShellItem *, IShellItem *, LPCWSTR) override { return E_ABORT; }
    HRESULT STDMETHODCALLTYPE PostCopyItem(DWORD, IShellItem *, IShellItem *, LPCWSTR, HRESULT, IShellItem *) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreNewItem(DWORD, IShellItem *, LPCWSTR) override { return E_ABORT; }
    HRESULT STDMETHODCALLTYPE PostNewItem(DWORD, IShellItem *, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem *) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE UpdateProgress(UINT, UINT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ResetTimer() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PauseTimer() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ResumeTimer() override { return S_OK; }
};

HRESULT moveToBin(const fs::path & file, OnlyRecycle & sink)
{
    ComPtr<IFileOperation> operation;
    HRESULT result = CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&operation));
    if (SUCCEEDED(result))
        result = operation->SetOperationFlags(FOFX_RECYCLEONDELETE | FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI |
            FOF_SILENT | FOFX_EARLYFAILURE | FOF_NO_CONNECTED_ELEMENTS);
    ComPtr<IShellItem> item;
    if (SUCCEEDED(result))
        result = SHCreateItemFromParsingName(file.c_str(), nullptr, IID_PPV_ARGS(&item));
    if (SUCCEEDED(result))
        result = operation->DeleteItem(item.Get(), &sink);
    if (SUCCEEDED(result))
        result = operation->PerformOperations();
    return result;
}
}

bool hasRecycleBin()
{
    return true;
}

model::Result<void> canRecycleFile(const fs::path & file)
{
    std::error_code error;
    if (fs::symlink_status(file, error).type() != fs::file_type::regular)
        return refuse(file, "it is not an ordinary file or does not exist");
    if (file.native().size() >= MAX_PATH)
        return refuse(file, "its path is too long for the recycle bin");
    const uint64_t size = fs::file_size(file, error);
    if (error)
        return refuse(file, "it cannot be read");

    std::wstring root(MAX_PATH, L'\0'), volume(MAX_PATH, L'\0');
    if (!GetVolumePathNameW(file.c_str(), root.data(), DWORD(root.size())))
        return refuse(file, "its drive is not known");
    if (GetDriveTypeW(root.c_str()) != DRIVE_FIXED)
        return refuse(file, "there is a recycle bin only on fixed drives of this computer");
    ULARGE_INTEGER drive_size;
    if (!GetVolumeNameForVolumeMountPointW(root.c_str(), volume.data(), DWORD(volume.size())) ||
        !GetDiskFreeSpaceExW(root.c_str(), nullptr, &drive_size, nullptr))
        return refuse(file, "its drive is not known");
    const size_t start = volume.find(L'{'), end = volume.find(L'}');
    if (start == volume.npos || end == volume.npos)
        return refuse(file, "its drive is not known");

    const std::wstring settings = std::wstring(BIN_SETTINGS) + L"\\Volume\\" + volume.substr(start, end + 1 - start);
    if (readSetting(HKEY_CURRENT_USER, settings, L"NukeOnDelete").value_or(0) != 0 ||
        readSetting(HKEY_CURRENT_USER, BIN_SETTINGS, L"NukeOnDelete").value_or(0) != 0 ||
        readSetting(HKEY_CURRENT_USER, POLICIES, L"NoRecycleFiles").value_or(0) != 0 ||
        readSetting(HKEY_LOCAL_MACHINE, POLICIES, L"NoRecycleFiles").value_or(0) != 0)
        return refuse(file, "the recycle bin of its drive is turned off");

    uint64_t capacity = drive_size.QuadPart / SMALLEST_USUAL_SHARE;
    if (const auto megabytes = readSetting(HKEY_CURRENT_USER, settings, L"MaxCapacity"))
        capacity = *megabytes * MEGABYTE;
    for (const HKEY policy : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE})
        if (const auto percent = readSetting(policy, POLICIES, L"RecycleBinSize"))
            capacity = std::min<uint64_t>(capacity, drive_size.QuadPart / 100 * *percent);
    SHQUERYRBINFO bin{sizeof(bin)};
    if (FAILED(SHQueryRecycleBinW(root.c_str(), &bin)))
        return refuse(file, "the recycle bin of its drive cannot be read");
    if (uint64_t(bin.i64Size) + size > capacity)
        return refuse(file, "the recycle bin of its drive has not enough room");
    return {};
}

/// Windows does not promise that it never deletes. So the file has a second name until it is surely in the bin, and gets its
/// place back when it is not.
model::Result<fs::path> recycleFile(const fs::path & file)
{
    if (const auto possible = canRecycleFile(file); !possible)
        return std::unexpected(possible.error());
    const fs::path second = fs::path(file) += L".pixellight-recycling";
    if (!CreateHardLinkW(second.c_str(), file.c_str(), nullptr))
    {
        const DWORD error = GetLastError();
        if (error == ERROR_ALREADY_EXISTS)
            return refuse(file, toUtf8(second) + " is in the way");
        return refuse(file, std::format("it could not be secured before (system error {})", error));
    }
    const FileKey key(second);
    if (!key.is_known)
    {
        removeSecondName(second);
        return refuse(file, "its drive cannot tell files apart");
    }
    OnlyRecycle sink;
    HRESULT result = E_FAIL;
    {
        const ComThread com;
        if (com.isReady())
            result = moveToBin(file, sink);
    }
    if (key.isSameFile(FileKey(file)))
    {
        const std::string left = removeSecondName(second) ? "" : ". It has a second name now: " + toUtf8(second);
        return refuse(file, std::format("Windows did not put it in the recycle bin (error {:08x}){}", uint32_t(result), left));
    }
    if (!sink.in_bin.empty() && key.isSameFile(FileKey(sink.in_bin)))
        return removeSecondName(second) ? fs::path() : second;
    if (MoveFileExW(second.c_str(), file.c_str(), MOVEFILE_WRITE_THROUGH))
        return refuse(file, "Windows would have deleted it");
    return std::unexpected(model::Error{model::ErrorCode::IoFailure,
        std::format("Windows would have deleted {}. It was saved as {}", toUtf8(file), toUtf8(second))});
}
}
