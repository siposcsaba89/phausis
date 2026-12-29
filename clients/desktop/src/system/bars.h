#pragma once

namespace desktop::system
{
/// The bars of Android with the clock and the buttons. A swipe from the edge shows them for a moment while they are hidden.
#ifdef __ANDROID__
void showBars(bool are_shown);
/// Like its home button.
void goToBackground();
#else
inline void showBars(bool) {}
inline void goToBackground() {}
#endif
}
