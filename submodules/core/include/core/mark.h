#pragma once

namespace core
{
enum class Flag
{
    None,
    Picked,
    Rejected
};

/// How the user sorted a photo. It is saved with the edit but is no part of it.
struct Mark
{
    static constexpr int MAX_RATING = 5;

    int rating = 0; /// stars, 0: not rated
    Flag flag = Flag::None;

    bool operator==(const Mark &) const = default;
};
}
