#pragma once

#include <limits>
#include <optional>
#include <vector>
#include <model/render.h>

namespace desktop
{
struct PictureTime
{
    double ms = 0.0;
    bool is_exact = false; /// false: the renderer may have done something else as well
};

/// How large a picture can be while something moves, from the time that the last ones took.
class MovingSize
{
public:
    void add(const model::RenderRequest & picture, const PictureTime & time);
    /// During a movement pictures only become smaller. They can grow again when the next one starts.
    void setMoving(bool is_moving);
    /// Infinite until pictures turn out to be slow.
    double mostPixels() const;
private:
    struct Measured
    {
        double pixels;
        double ms;
    };

    /// So that the slowest or the fastest of the last pictures takes the wanted time.
    void choose(bool by_slowest);

    std::vector<Measured> m_last;
    std::optional<model::RenderRequest> m_before;
    double m_most = std::numeric_limits<double>::infinity();
    bool m_is_moving = false;
};
}
