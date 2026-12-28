#include <picked/documents.h>

#include <cerrno>
#include <iterator>
#include <string>
#include <fcntl.h>
#include <jni.h>

namespace fs = std::filesystem;

namespace picked
{
namespace
{
constexpr std::string_view TOP = "/picked/";
constexpr jint ROOM = 16;
constexpr size_t NUMBERS = 3; /// for each document, see PickedFolders.java

struct Java
{
    JavaVM * machine = nullptr;
    jobject folders = nullptr;
    jmethodID read = nullptr;
    jmethodID open = nullptr;
    jmethodID rename = nullptr;
    jmethodID remove = nullptr;
    jmethodID create_folder = nullptr;
};
Java java;

/// A thread that has called Java must say so before it ends.
struct Thread
{
    JNIEnv * environment = nullptr;
    bool is_ours = false;

    Thread()
    {
        if (!java.machine || java.machine->GetEnv(reinterpret_cast<void **>(&environment), JNI_VERSION_1_6) == JNI_OK)
            return;
        is_ours = java.machine->AttachCurrentThread(&environment, nullptr) == JNI_OK;
    }
    ~Thread()
    {
        if (is_ours)
            java.machine->DetachCurrentThread();
    }
};

/// The objects that are made for one call.
class Call
{
public:
    Call()
    {
        thread_local Thread thread;
        m_java = java.folders ? thread.environment : nullptr;
        if (m_java)
            m_java->PushLocalFrame(ROOM);
    }
    ~Call()
    {
        if (m_java)
            m_java->PopLocalFrame(nullptr);
    }
    Call(const Call &) = delete;
    Call & operator=(const Call &) = delete;

    explicit operator bool() const { return m_java; }
    JNIEnv * operator->() const { return m_java; }
    jstring text(const fs::path & path) const
    {
        const std::u16string wide = path.u16string();
        return m_java->NewString(reinterpret_cast<const jchar *>(wide.data()), jsize(wide.size()));
    }
    fs::path path(jstring text) const
    {
        std::u16string wide(size_t(m_java->GetStringLength(text)), u'\0');
        m_java->GetStringRegion(text, 0, jsize(wide.size()), reinterpret_cast<jchar *>(wide.data()));
        return wide;
    }
    /// Our Java functions catch what they expect, so this is only for the rest.
    bool failed() const
    {
        if (!m_java->ExceptionCheck())
            return false;
        m_java->ExceptionDescribe();
        m_java->ExceptionClear();
        return true;
    }
private:
    JNIEnv * m_java = nullptr;
};

std::error_code toError(int number)
{
    return {number, std::generic_category()};
}

/// Zero or more, or an error of errno below zero.
template <typename... Values>
int ask(jmethodID method, const Values &... values)
{
    const Call call;
    if (!call)
        return -EIO;
    const auto convert = [&](const auto & value) {
        if constexpr (std::is_integral_v<std::remove_cvref_t<decltype(value)>>)
            return jint(value);
        else
            return call.text(value);
    };
    const jint result = call->CallIntMethod(java.folders, method, convert(values)...);
    return call.failed() ? -EIO : int(result);
}

template <typename... Values>
std::error_code change(jmethodID method, const Values &... values)
{
    const int result = ask(method, values...);
    return result < 0 ? toError(-result) : std::error_code();
}

Answer<std::vector<Document>> read(const fs::path & path, bool is_inside)
{
    const Call call;
    if (!call)
        return std::unexpected(toError(EIO));
    const auto answer = static_cast<jobjectArray>(call->CallObjectMethod(java.folders, java.read, call.text(path), jboolean(is_inside)));
    if (call.failed() || !answer)
        return std::unexpected(toError(EIO));
    const auto names = static_cast<jobjectArray>(call->GetObjectArrayElement(answer, 0));
    const auto java_numbers = static_cast<jlongArray>(call->GetObjectArrayElement(answer, 1));
    std::vector<jlong> numbers(size_t(call->GetArrayLength(java_numbers)));
    call->GetLongArrayRegion(java_numbers, 0, jsize(numbers.size()), numbers.data());
    if (!names)
        return std::unexpected(toError(int(numbers.at(0))));
    std::vector<Document> documents;
    documents.reserve(numbers.size() / NUMBERS);
    for (size_t i = 0; i < numbers.size() / NUMBERS; ++i)
    {
        const auto name = static_cast<jstring>(call->GetObjectArrayElement(names, jsize(i)));
        documents.push_back({call.path(name), numbers[i * NUMBERS] != 0, uint64_t(numbers[i * NUMBERS + 1]), numbers[i * NUMBERS + 2]});
        call->DeleteLocalRef(name);
    }
    return documents;
}
}

bool isPicked(const fs::path & path)
{
    return path.native().starts_with(TOP);
}

fs::path driveOf(const fs::path & path)
{
    const fs::path drive = *std::next(path.begin(), 2);
    return drive == "primary" || drive == "home" ? fs::path("/storage/emulated/0") : "/storage" / drive;
}

Answer<Document> find(const fs::path & path)
{
    return read(path, false).transform([](std::vector<Document> && found) { return std::move(found.front()); });
}

Answer<std::vector<Document>> list(const fs::path & folder)
{
    return read(folder, true);
}

int open(const fs::path & file, int flags)
{
    const int result = ask(java.open, file, (flags & O_ACCMODE) != O_RDONLY, (flags & O_EXCL) != 0);
    if (result >= 0)
        return result;
    errno = -result;
    return -1;
}

std::error_code rename(const fs::path & from, const fs::path & to)
{
    return change(java.rename, from, to);
}

std::error_code remove(const fs::path & file)
{
    return change(java.remove, file);
}

std::error_code createFolder(const fs::path & folder)
{
    return change(java.create_folder, folder);
}
}

extern "C" JNIEXPORT void JNICALL Java_com_pixellight_app_PickedFolders_connect(JNIEnv * environment, jobject folders)
{
    using picked::java;
    const jclass type = environment->GetObjectClass(folders);
    const auto method = [&](const char * name, const char * types) { return environment->GetMethodID(type, name, types); };
    java.read = method("read", "(Ljava/lang/String;Z)[Ljava/lang/Object;");
    java.open = method("open", "(Ljava/lang/String;ZZ)I");
    java.rename = method("rename", "(Ljava/lang/String;Ljava/lang/String;)I");
    java.remove = method("remove", "(Ljava/lang/String;)I");
    java.create_folder = method("createFolder", "(Ljava/lang/String;)I");
    environment->GetJavaVM(&java.machine);
    java.folders = environment->NewGlobalRef(folders);
}
