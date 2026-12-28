#include <system/android_calls.h>

#include <jni.h>
#include <SDL3/SDL_system.h>

namespace desktop::system::android
{
namespace
{
/// The activity, and all objects that are made for one call.
class Activity
{
public:
    Activity() :
        m_java(static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv()))
    {
        m_java->PushLocalFrame(ROOM);
        m_activity = static_cast<jobject>(SDL_GetAndroidActivity());
    }
    ~Activity()
    {
        if (m_java->ExceptionCheck())
        {
            m_java->ExceptionDescribe();
            m_java->ExceptionClear();
        }
        m_java->PopLocalFrame(nullptr);
    }
    Activity(const Activity &) = delete;
    Activity & operator=(const Activity &) = delete;

    JNIEnv * operator->() const { return m_java; }
    operator jobject() const { return m_activity; }
    jmethodID method(const char * name, const std::string & types) const
    {
        const jmethodID method = m_activity ? m_java->GetMethodID(m_java->GetObjectClass(m_activity), name, types.c_str()) : nullptr;
        return method;
    }
    std::string text(jobject object) const
    {
        const auto java_text = static_cast<jstring>(object);
        const char * characters = java_text ? m_java->GetStringUTFChars(java_text, nullptr) : nullptr;
        if (!characters)
            return {};
        std::string result = characters;
        m_java->ReleaseStringUTFChars(java_text, characters);
        return result;
    }
private:
    static constexpr jint ROOM = 64;

    JNIEnv * m_java;
    jobject m_activity = nullptr;
};
}

bool ask(const char * method)
{
    const Activity activity;
    const jmethodID id = activity.method(method, "()Z");
    return id && activity->CallBooleanMethod(activity, id);
}

void call(const char * method, std::initializer_list<std::string> texts)
{
    const Activity activity;
    std::string types = "(";
    std::vector<jvalue> values;
    for (const std::string & text : texts)
    {
        types += "Ljava/lang/String;";
        values.push_back({.l = activity->NewStringUTF(text.c_str())});
    }
    if (const jmethodID id = activity.method(method, types + ")V"))
        activity->CallVoidMethodA(activity, id, values.data());
}

std::vector<std::string> askTexts(const char * method)
{
    const Activity activity;
    std::vector<std::string> result;
    const jmethodID id = activity.method(method, "()[Ljava/lang/String;");
    const auto texts = id ? static_cast<jobjectArray>(activity->CallObjectMethod(activity, id)) : nullptr;
    if (texts && !activity->ExceptionCheck())
        for (jsize i = 0; i < activity->GetArrayLength(texts); ++i)
            result.push_back(activity.text(activity->GetObjectArrayElement(texts, i)));
    return result;
}

std::optional<std::string> askText(const char * method, const std::string & text)
{
    const Activity activity;
    const jmethodID id = activity.method(method, "(Ljava/lang/String;)Ljava/lang/String;");
    const jobject answer = id ? activity->CallObjectMethod(activity, id, activity->NewStringUTF(text.c_str())) : nullptr;
    return answer && !activity->ExceptionCheck() ? std::optional(activity.text(answer)) : std::nullopt;
}
}
