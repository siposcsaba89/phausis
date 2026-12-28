#pragma once

#include <functional>
#include <memory>

namespace desktop::system::android
{
/// Calls the function whenever the app comes back to the front, as long as the result exists. From another thread.
std::shared_ptr<void> onReturn(std::function<void()> function);
}
