#pragma once

namespace cvl
{
namespace gui
{
    Eigen::Vector2f imvec2eigen(const ImVec2 & v)
    {
        return Eigen::Vector2f(v.x, v.y);
    }

    ImVec2 eigen2imvec(const Eigen::Vector2f & v)
    {
        return ImVec2(v.x(), v.y());
    }

    // NB: You can use math functions/operators on ImVec2 if you #define IMGUI_DEFINE_MATH_OPERATORS and #include "imgui_internal.h"
    // Here we only declare simple +/- operators so others don't leak into the demo code.
    static inline ImVec2 operator+(const ImVec2& lhs, const ImVec2& rhs) { return ImVec2(lhs.x + rhs.x, lhs.y + rhs.y); }
    static inline ImVec2 operator-(const ImVec2& lhs, const ImVec2& rhs) { return ImVec2(lhs.x - rhs.x, lhs.y - rhs.y); }

}
}