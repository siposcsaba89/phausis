#include <system/bars.h>

#include <system/android_calls.h>

namespace desktop::system
{
void showBars(bool are_shown)
{
    android::call(are_shown ? "showBars" : "hideBars", {});
}

void goToBackground()
{
    android::call("goToBackground", {});
}
}
