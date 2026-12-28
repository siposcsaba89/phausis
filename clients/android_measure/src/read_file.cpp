#include <cerrno>
#include <chrono>
#include <vector>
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
