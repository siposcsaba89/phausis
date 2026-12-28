#include <cerrno>
#include <chrono>
#include <string>
#include <vector>
#include <dirent.h>
#include <fcntl.h>
#include <jni.h>
#include <unistd.h>

namespace
{
jlongArray toArray(JNIEnv * java, const std::vector<jlong> & values)
{
    const jlongArray array = java->NewLongArray(static_cast<jsize>(values.size()));
    java->SetLongArrayRegion(array, 0, static_cast<jsize>(values.size()), values.data());
    return array;
}
}

extern "C" JNIEXPORT jlongArray JNICALL Java_com_pixellight_measure_FolderReader_read(JNIEnv * java, jclass, jstring path, jint file)
{
    using Clock = std::chrono::steady_clock;
    const auto since = [](Clock::time_point start) { return static_cast<jlong>(std::chrono::nanoseconds(Clock::now() - start).count()); };
    std::vector<char> buffer(1 << 20);
    const Clock::time_point start = Clock::now();
    if (path)
    {
        const char * name = java->GetStringUTFChars(path, nullptr);
        file = ::open(name, O_RDONLY | O_CLOEXEC);
        const int error = errno;
        java->ReleaseStringUTFChars(path, name);
        if (file < 0)
            return toArray(java, {error});
    }
    const jlong opened = path ? since(start) : 0;
    const Clock::time_point reading = Clock::now();
    jlong first = 0;
    jlong bytes = 0;
    ssize_t count = 0;
    while ((count = ::pread(file, buffer.data(), buffer.size(), bytes)) > 0)
    {
        bytes += count;
        if (first == 0 && bytes >= static_cast<jlong>(buffer.size()))
            first = since(reading);
    }
    const int error = errno;
    const jlong all = since(reading);
    if (path)
        ::close(file);
    if (count < 0)
        return toArray(java, {error});
    return toArray(java, {opened, first ? first : all, all, bytes});
}

extern "C" JNIEXPORT jobjectArray JNICALL Java_com_pixellight_measure_FolderReader_names(JNIEnv * java, jclass, jint folder)
{
    DIR * const entries = ::fdopendir(::dup(folder));
    if (!entries)
        return nullptr;
    ::rewinddir(entries);
    std::vector<std::string> names;
    while (true)
    {
        errno = 0;
        const dirent * const entry = ::readdir(entries);
        if (!entry)
            break;
        if (const std::string name = entry->d_name; name != "." && name != "..")
            names.push_back(name);
    }
    const bool failed = errno != 0;
    ::closedir(entries);
    if (failed)
        return nullptr;
    const jobjectArray array = java->NewObjectArray(static_cast<jsize>(names.size()), java->FindClass("[B"), nullptr);
    for (jsize i = 0; i < static_cast<jsize>(names.size()); ++i)
    {
        const jsize length = static_cast<jsize>(names[i].size());
        const jbyteArray name = java->NewByteArray(length);
        java->SetByteArrayRegion(name, 0, length, reinterpret_cast<const jbyte *>(names[i].data()));
        java->SetObjectArrayElement(array, i, name);
        java->DeleteLocalRef(name);
    }
    return array;
}
