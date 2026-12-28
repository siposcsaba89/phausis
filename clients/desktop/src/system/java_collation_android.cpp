#include <system/java_collation_android.h>

#include <jni.h>
#include <SDL3/SDL_system.h>

namespace desktop::system
{
namespace
{
constexpr jint ROOM = 8;
constexpr jint SECONDARY = 1;

struct Collator
{
    jobject object = nullptr;
    jmethodID key = nullptr;
    jmethodID bytes = nullptr;
};

Collator openCollator(JNIEnv * java)
{
    const jclass type = java->FindClass("android/icu/text/Collator");
    const jobject collator = java->CallStaticObjectMethod(type,
        java->GetStaticMethodID(type, "getInstance", "()Landroid/icu/text/Collator;"));
    java->CallVoidMethod(collator, java->GetMethodID(type, "setStrength", "(I)V"), SECONDARY);
    // several threads may use it then
    java->CallObjectMethod(collator, java->GetMethodID(type, "freeze", "()Landroid/icu/text/Collator;"));
    return {java->NewGlobalRef(collator),
        java->GetMethodID(type, "getCollationKey", "(Ljava/lang/String;)Landroid/icu/text/CollationKey;"),
        java->GetMethodID(java->FindClass("android/icu/text/CollationKey"), "toByteArray", "()[B")};
}
}

std::optional<std::string> javaCollationKey(std::u16string_view text)
{
    auto * const java = static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv());
    if (!java || java->PushLocalFrame(ROOM) != JNI_OK)
        return std::nullopt;
    static const Collator collator = openCollator(java);
    const jstring java_text = java->NewString(reinterpret_cast<const jchar *>(text.data()), jsize(text.size()));
    const jobject key = java->CallObjectMethod(collator.object, collator.key, java_text);
    const auto bytes = static_cast<jbyteArray>(java->CallObjectMethod(key, collator.bytes));
    std::string result(size_t(java->GetArrayLength(bytes)), '\0');
    java->GetByteArrayRegion(bytes, 0, jsize(result.size()), reinterpret_cast<jbyte *>(result.data()));
    java->PopLocalFrame(nullptr);
    return result;
}
}
