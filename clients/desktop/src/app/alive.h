#pragma once

#include <memory>
#include <utility>

namespace desktop
{
/// For answers that can come after the end of the object that has this as a member.
class Alive
{
public:
    /// The function does nothing after the end.
    template <typename Function>
    auto guard(Function function) const
    {
        return [alive = std::weak_ptr(m_alive), function = std::move(function)](auto &&... arguments) {
            if (alive.lock())
                function(std::forward<decltype(arguments)>(arguments)...);
        };
    }
private:
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};
}
