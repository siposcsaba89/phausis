#include <picked/camera_places.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>
#include <core/file_system.h>
#include <core/local_time.h>
#include <java_call.h>
#include <network_camera.h>
#include <unistd.h>

namespace fs = std::filesystem;

namespace picked
{
namespace
{
constexpr std::string_view TOP = "/camera/";
constexpr size_t NUMBERS = 3; /// for each file, see CameraFiles.java
constexpr std::chrono::milliseconds LOADING_PAUSE{200};

enum Status : core::DeviceStatus
{
    OK = 0,
    FAILED = 0x80004005,
    ACCESS_DENIED = 0x80070005,
    NO_SUCH_DEVICE = 0x800701B1,
    ABORTED = 0x800703E3
};

struct Java
{
    jobject files = nullptr;
    jmethodID list = nullptr;
    jmethodID open = nullptr;
    jmethodID is_there = nullptr;
    jmethodID device_name = nullptr;
};
Java java;

core::DeviceStatus toStatus(int error)
{
    return error == EACCES ? ACCESS_DENIED : error == ENODEV ? NO_SUCH_DEVICE : FAILED;
}

std::string toText(const Call & call, jstring text)
{
    return core::toUtf8(call.path(text));
}

class Camera final : public core::CameraDevice
{
public:
    explicit Camera(std::string id) : m_id(std::move(id)) {}
    ~Camera() override
    {
        closeFile();
    }

    core::DeviceStatus open() override
    {
        const Call call;
        if (!call || !java.files)
            return FAILED;
        const jboolean is_there = call->CallBooleanMethod(java.files, java.is_there, call.text(m_id));
        return !call.failed() && is_there ? OK : NO_SUCH_DEVICE;
    }

    /// Android gives a long folder in parts and says that it still loads.
    core::DeviceStatus list(const std::string & folder, std::vector<std::string> & ids) override
    {
        m_is_cancelled = false;
        for (;;)
        {
            bool is_loading = false;
            const core::DeviceStatus status = listOnce(folder, ids, is_loading);
            if (m_is_cancelled)
                return ABORTED;
            if (status != OK || !is_loading)
                return status;
            std::this_thread::sleep_for(LOADING_PAUSE);
        }
    }

    core::DeviceStatus describe(const std::string & id, core::CameraObject & object) override
    {
        if (id.empty())
            return open();
        const auto known = m_objects.find(id);
        if (known == m_objects.end())
            return FAILED;
        object = known->second;
        return OK;
    }

    core::DeviceStatus openFile(const std::string & id) override { return openStream(id, false); }
    core::DeviceStatus openThumbnail(const std::string & id) override { return openStream(id, true); }

    core::DeviceStatus read(std::span<char> data, size_t & count) override
    {
        count = 0;
        for (;;)
        {
            if (m_is_cancelled)
                return ABORTED;
            const ssize_t size = ::read(m_file, data.data(), data.size());
            if (size < 0 && errno == EINTR)
                continue;
            if (size < 0)
                return FAILED;
            count = size_t(size);
            return OK;
        }
    }

    void closeFile() override
    {
        if (m_file >= 0)
            ::close(m_file);
        m_file = -1;
    }

    /// Android cannot end a call to a camera, so this only keeps the next one from starting.
    void cancel() override
    {
        m_is_cancelled = true;
    }
    uint64_t signsOfLife() const override { return m_signs; }
private:
    core::DeviceStatus listOnce(const std::string & folder, std::vector<std::string> & ids, bool & is_loading)
    {
        const Call call;
        if (!call || !java.files)
            return FAILED;
        const auto answer = static_cast<jobjectArray>(call->CallObjectMethod(java.files, java.list, call.text(m_id), call.text(folder)));
        if (call.failed() || !answer)
            return FAILED;
        const auto java_ids = static_cast<jobjectArray>(call->GetObjectArrayElement(answer, 0));
        const auto names = static_cast<jobjectArray>(call->GetObjectArrayElement(answer, 1));
        const auto java_numbers = static_cast<jlongArray>(call->GetObjectArrayElement(answer, 2));
        std::vector<jlong> numbers(size_t(call->GetArrayLength(java_numbers)));
        call->GetLongArrayRegion(java_numbers, 0, jsize(numbers.size()), numbers.data());
        if (!java_ids)
        {
            is_loading = numbers.at(0) == 0;
            if (is_loading && std::exchange(m_loaded, numbers.at(1)) != numbers.at(1))
                ++m_signs;
            return is_loading ? OK : toStatus(int(numbers.at(0)));
        }
        ids.clear();
        for (size_t i = 0; i < numbers.size() / NUMBERS; ++i)
        {
            const auto id = static_cast<jstring>(call->GetObjectArrayElement(java_ids, jsize(i)));
            const auto name = static_cast<jstring>(call->GetObjectArrayElement(names, jsize(i)));
            const int64_t changed = numbers[i * NUMBERS + 2];
            ids.push_back(toText(call, id));
            m_objects[ids.back()] = {.name = toText(call, name), .is_folder = numbers[i * NUMBERS] != 0,
                .size = uint64_t(numbers[i * NUMBERS + 1]),
                .modified = changed == 0 ? std::nullopt : core::toLocalTime(std::chrono::sys_seconds(std::chrono::seconds(changed / 1000)))};
            call->DeleteLocalRef(id);
            call->DeleteLocalRef(name);
        }
        return OK;
    }

    core::DeviceStatus openStream(const std::string & id, bool is_thumbnail)
    {
        m_is_cancelled = false;
        closeFile();
        const Call call;
        if (!call || !java.files)
            return FAILED;
        const jint file = call->CallIntMethod(java.files, java.open, call.text(m_id), call.text(id), jboolean(is_thumbnail));
        if (call.failed())
            return FAILED;
        if (file < 0)
            return toStatus(-file);
        m_file = file;
        return OK;
    }

    std::string m_id;
    std::map<std::string, core::CameraObject> m_objects;
    int m_file = -1;
    jlong m_loaded = 0; /// files of the folder that Android still reads
    std::atomic<uint64_t> m_signs = 0;
    std::atomic<bool> m_is_cancelled = false;
};

/// The same until the device is set back. Another app gets another one.
std::string deviceName()
{
    const Call call;
    if (!call || !java.files)
        return {};
    const auto name = static_cast<jstring>(call->CallObjectMethod(java.files, java.device_name));
    return call.failed() || !name ? std::string() : toText(call, name);
}

class CameraPlaces final : public core::ImportPlaces
{
public:
    model::Result<std::vector<core::ImportPlace>> list() override { return {}; }
    std::shared_ptr<void> watch(std::function<void()>) override { return nullptr; }
    bool canFind() const override { return false; }

    std::shared_ptr<core::CameraDevice> open(const core::ImportPlace & camera) override
    {
        return std::make_shared<Camera>(camera.camera);
    }

    /// Such as /camera/Canon EOS 77D/<what Android calls it>
    core::ImportPlace chosen(const fs::path & folder) const override
    {
        if (!folder.native().starts_with(TOP))
            return ImportPlaces::chosen(folder);
        return {.name = core::toUtf8(folder.parent_path().filename()), .camera = core::toUtf8(folder.filename())};
    }
};
}

std::shared_ptr<core::ImportPlaces> cameraPlaces()
{
    return core::withNetworkCameras(std::make_shared<CameraPlaces>(), deviceName());
}
}

extern "C" JNIEXPORT void JNICALL Java_app_phausis_CameraFiles_connect(JNIEnv * environment, jobject files)
{
    using picked::java;
    const jclass type = environment->GetObjectClass(files);
    java.list = environment->GetMethodID(type, "list", "(Ljava/lang/String;Ljava/lang/String;)[Ljava/lang/Object;");
    java.open = environment->GetMethodID(type, "open", "(Ljava/lang/String;Ljava/lang/String;Z)I");
    java.is_there = environment->GetMethodID(type, "isThere", "(Ljava/lang/String;)Z");
    java.device_name = environment->GetMethodID(type, "deviceName", "()Ljava/lang/String;");
    environment->GetJavaVM(&picked::javaMachine());
    java.files = environment->NewGlobalRef(files);
}
