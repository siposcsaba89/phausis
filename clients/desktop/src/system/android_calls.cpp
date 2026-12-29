#include <system/android_calls.h>

#include <filesystem>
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
    /// The functions of Java for UTF-8 use another form of it and end the program for some letters.
    std::string text(jobject object) const
    {
        const auto java_text = static_cast<jstring>(object);
        std::u16string wide(java_text ? size_t(m_java->GetStringLength(java_text)) : 0, u'\0');
        if (java_text)
            m_java->GetStringRegion(java_text, 0, jsize(wide.size()), reinterpret_cast<jchar *>(wide.data()));
        return std::filesystem::path(wide).string();
    }
    jstring toJava(const std::string & text) const
    {
        const std::u16string wide = std::filesystem::path(text).u16string();
        return m_java->NewString(reinterpret_cast<const jchar *>(wide.data()), jsize(wide.size()));
    }
    std::vector<jvalue> values(std::initializer_list<std::string> texts) const
    {
        std::vector<jvalue> result;
        for (const std::string & text : texts)
            result.push_back({.l = toJava(text)});
        return result;
    }
    jobjectArray list(const std::vector<std::string> & texts) const
    {
        const jobjectArray result = m_java->NewObjectArray(jsize(texts.size()), m_java->FindClass("java/lang/String"), nullptr);
        for (size_t i = 0; result && i < texts.size(); ++i)
        {
            const jstring text = toJava(texts[i]);
            m_java->SetObjectArrayElement(result, jsize(i), text);
            m_java->DeleteLocalRef(text);
        }
        return result;
    }
private:
    static constexpr jint ROOM = 64;

    JNIEnv * m_java;
    jobject m_activity = nullptr;
};

std::string typesOf(std::initializer_list<std::string> texts, const char * answer)
{
    std::string types = "(";
    for (size_t i = 0; i < texts.size(); ++i)
        types += "Ljava/lang/String;";
    return types + ")" + answer;
}
}

bool ask(const char * method)
{
    const Activity activity;
    const jmethodID id = activity.method(method, "()Z");
    return id && activity->CallBooleanMethod(activity, id);
}

bool askAbout(const char * method, const std::vector<std::string> & texts)
{
    const Activity activity;
    const jmethodID id = activity.method(method, "([Ljava/lang/String;)Z");
    return id && activity->CallBooleanMethod(activity, id, activity.list(texts)) && !activity->ExceptionCheck();
}

void call(const char * method, std::initializer_list<std::string> texts)
{
    const Activity activity;
    if (const jmethodID id = activity.method(method, typesOf(texts, "V")))
        activity->CallVoidMethodA(activity, id, activity.values(texts).data());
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

std::optional<std::string> askText(const char * method, std::initializer_list<std::string> texts)
{
    const Activity activity;
    const jmethodID id = activity.method(method, typesOf(texts, "Ljava/lang/String;"));
    const jobject answer = id ? activity->CallObjectMethodA(activity, id, activity.values(texts).data()) : nullptr;
    return answer && !activity->ExceptionCheck() ? std::optional(activity.text(answer)) : std::nullopt;
}
}
