#include <logic/moving_size.h>

#include <algorithm>
#include <utility>

namespace desktop
{
namespace
{
constexpr size_t ENOUGH = 3; /// one slow picture means nothing
constexpr double WANTED_MS = 33.0;
constexpr double TOO_SLOW_MS = 40.0;
constexpr double FAST_MS = 20.0; /// far from the wanted time, so the size does not go up and down
/// About 670 x 450. The small whole photo behind the picture is hardly less sharp.
constexpr double SMALLEST = 0.3e6;
}

void MovingSize::add(const model::RenderRequest & picture, const PictureTime & time)
{
    const std::optional<model::RenderRequest> before = std::exchange(m_before, picture);
    const double pixels = double(picture.output_size.width) * picture.output_size.height;
    const bool may_load_or_sharpen = !picture.may_be_unfinished || !before || before->photo != picture.photo ||
        before->state->detail != picture.state->detail;
    if (may_load_or_sharpen || pixels > m_most || (!time.is_exact && time.ms > TOO_SLOW_MS))
        return;
    if (m_last.size() == ENOUGH)
        m_last.erase(m_last.begin());
    m_last.push_back({pixels, time.ms});
    if (m_last.size() == ENOUGH && m_most > SMALLEST &&
        std::ranges::all_of(m_last, [](const Measured & one) { return one.ms > TOO_SLOW_MS; }))
        choose(false);
}

void MovingSize::setMoving(bool is_moving)
{
    const bool starts = !std::exchange(m_is_moving, is_moving) && is_moving;
    if (starts && m_last.size() == ENOUGH && m_most < std::numeric_limits<double>::infinity() &&
        std::ranges::all_of(m_last, [](const Measured & one) { return one.ms < FAST_MS; }))
        choose(true);
}

double MovingSize::mostPixels() const
{
    return m_most;
}

void MovingSize::choose(bool by_slowest)
{
    const auto [slowest, fastest] = std::ranges::minmax(m_last, {}, [](const Measured & one) { return one.pixels / std::max(one.ms, 0.1); });
    const Measured & one = by_slowest ? slowest : fastest;
    m_most = std::max(SMALLEST, one.pixels / std::max(one.ms, 0.1) * WANTED_MS);
    m_last.clear();
}
}
