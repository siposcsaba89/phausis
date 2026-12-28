#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <jni.h>
#include <common/program.h>
#include <measure.h>

namespace
{
std::string toText(JNIEnv * java, jstring text)
{
    const char * characters = java->GetStringUTFChars(text, nullptr);
    std::string result = characters;
    java->ReleaseStringUTFChars(text, characters);
    return result;
}
}

extern "C" JNIEXPORT void JNICALL Java_com_pixellight_measure_MeasureActivity_run(JNIEnv * java, jobject activity, jstring folder, jstring commands)
{
    const std::filesystem::path data = toText(java, folder);
    std::filesystem::create_directories(data / "tmp");
    for (const auto & [name, place] : {std::pair("TMPDIR", "tmp"), {"HOME", "home"}, {"XDG_DATA_HOME", "home/data"},
             {"XDG_CACHE_HOME", "home/cache"}, {"XDG_CONFIG_HOME", "home/config"}})
        ::setenv(name, (data / place).c_str(), 1);
    std::freopen((data / "results.txt").c_str(), "a", stdout);
    std::freopen((data / "errors.txt").c_str(), "a", stderr);
    common::setProgramFolder(data / "program");
    const jmethodID show = java->GetMethodID(java->GetObjectClass(activity), "show", "(Ljava/lang/String;)V");
    measure::run(toText(java, commands), [&](const std::string & text) {
        const jstring line = java->NewStringUTF(text.c_str());
        java->CallVoidMethod(activity, show, line);
        java->DeleteLocalRef(line);
    });
}
