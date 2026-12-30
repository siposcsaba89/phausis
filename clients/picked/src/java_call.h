#pragma once

#include <filesystem>
#include <string>
#include <jni.h>

namespace picked
{
namespace fs = std::filesystem;

constexpr jint ROOM = 16;

/// Set by the first connect().
inline JavaVM *& javaMachine()
{
    static JavaVM * machine = nullptr;
    return machine;
}

/// A thread that has called Java must say so before it ends.
struct Thread
{
    JNIEnv * environment = nullptr;
    bool is_ours = false;

    Thread()
    {
        if (!javaMachine() || javaMachine()->GetEnv(reinterpret_cast<void **>(&environment), JNI_VERSION_1_6) == JNI_OK)
            return;
        is_ours = javaMachine()->AttachCurrentThread(&environment, nullptr) == JNI_OK;
    }
    ~Thread()
    {
        if (is_ours)
            javaMachine()->DetachCurrentThread();
    }
};

/// The objects that are made for one call.
class Call
{
public:
    Call()
    {
        thread_local Thread thread;
        m_java = thread.environment;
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
}
