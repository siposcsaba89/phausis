#pragma once

#include <functional>
#include <string>

/// The notification of Android for long work. While it is there, the work goes on in the background.
namespace desktop::system
{
struct WorkNotice
{
    std::string title;
    std::string text;
    std::string cancel; /// the button, or empty
    std::string channel; /// the name of this kind of notifications in the settings of Android
    int percent = 0;
};

#ifdef __ANDROID__
inline constexpr bool ANNOUNCES_WORK = true;
void showWork(const WorkNotice & notice);
void endWork();
/// The function is called from another thread. An empty one ends that.
void onWorkCancelled(std::function<void()> function);
#else
inline constexpr bool ANNOUNCES_WORK = false;
inline void showWork(const WorkNotice &) {}
inline void endWork() {}
inline void onWorkCancelled(std::function<void()>) {}
#endif
}
