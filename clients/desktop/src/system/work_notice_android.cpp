#include <system/work_notice.h>

#include <mutex>
#include <utility>
#include <jni.h>
#include <system/android_calls.h>

namespace desktop::system
{
namespace
{
std::mutex cancel_mutex;
std::function<void(uint64_t)> cancel;
}

void showWork(const WorkNotice & notice)
{
    android::call("showWork", {std::to_string(notice.job), notice.title, notice.text, notice.cancel, notice.channel, std::to_string(notice.percent)});
}

void endWork()
{
    android::call("endWork", {});
}

void onWorkCancelled(std::function<void(uint64_t)> function)
{
    const std::lock_guard lock(cancel_mutex);
    cancel = std::move(function);
}
}

extern "C" JNIEXPORT void JNICALL Java_com_pixellight_app_WorkService_cancelWork(JNIEnv *, jclass, jlong job)
{
    const std::lock_guard lock(desktop::system::cancel_mutex);
    if (desktop::system::cancel)
        desktop::system::cancel(uint64_t(job));
}
