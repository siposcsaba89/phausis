#include "app/comparison.h"

#include <algorithm>

namespace desktop
{
namespace
{
constexpr model::ViewId BEFORE_VIEW{3};

bool isOnGraphicsChip(const FinishedPicture & picture)
{
    return picture.picture && std::holds_alternative<std::shared_ptr<gpu::DisplayPicture>>(*picture.picture);
}

bool showTheSamePart(const FinishedPicture & picture, const FinishedPicture & other)
{
    return picture.photo_number == other.photo_number && picture.geometry == other.geometry &&
        picture.render.region == other.render.region;
}
}

Comparison::Comparison(std::shared_ptr<model::Renderer> renderer, PictureSource & edited, std::function<void()> on_ready) :
    m_renderer(renderer), m_before(std::move(renderer), std::move(on_ready), BEFORE_VIEW),
    m_halves{Half{.source = &edited}, Half{.source = &m_before}}
{
}

void Comparison::start(uint64_t last_edited)
{
    m_before_requests.askAgain();
    m_halves = {Half{.source = m_halves[0].source, .first = last_edited + 1},
                Half{.source = m_halves[1].source, .first = m_before_requests.last() + 1}};
    m_line.centre();
    m_is_on = true;
}

Comparison::Left Comparison::stop()
{
    m_is_on = false;
    m_line.release();
    if (m_told_edited)
        m_renderer->compare(m_told_edited->photo, m_told_edited->state, nullptr);
    m_told_edited.reset();
    m_told_before.reset();
    Left left{.late = std::move(half(Side::Edited).waiting)};
    if (auto & shown = half(Side::Edited).shown; shown && isOnGraphicsChip(*shown))
        left.edited = std::move(shown);
    if (auto & shown = half(Side::Before).shown; shown && isOnGraphicsChip(*shown))
        left.before = std::move(shown);
    for (Half & half : m_halves)
    {
        half.waiting.reset();
        half.shown.reset();
    }
    return left;
}

bool Comparison::isOn() const
{
    return m_is_on;
}

bool Comparison::isShown() const
{
    return m_is_on && m_halves[0].shown && m_halves[1].shown;
}

bool Comparison::showsOnePart() const
{
    return isShown() && showTheSamePart(*m_halves[0].shown, *m_halves[1].shown);
}

uint64_t Comparison::shownBefore() const
{
    const std::optional<FinishedPicture> & shown = m_halves[1].shown;
    return shown ? shown->number : 0;
}

CompareLine & Comparison::line()
{
    return m_line;
}

const CompareLine & Comparison::line() const
{
    return m_line;
}

void Comparison::prepare(const model::RenderRequest & edited, const model::RenderRequest & before)
{
    if (m_told_edited && m_told_edited->photo == edited.photo && m_told_edited->state->detail == edited.state->detail &&
        m_told_before->state->detail == before.state->detail)
        return;
    m_told_edited = edited;
    m_told_before = before;
    m_renderer->compare(edited.photo, edited.state, before.state);
}

PictureRequests & Comparison::requestsBefore()
{
    return m_before_requests;
}

void Comparison::request(Side side, PictureRequest request)
{
    Half & asked = half(side);
    asked.last = request.number;
    if (request.render.may_be_unfinished)
        asked.quick = request.number;
    asked.asked = request;
    asked.source->request(std::move(request));
}

void Comparison::put(Side side, FinishedPicture picture)
{
    Half & answered = half(side);
    if (picture.number < answered.first || picture.number <= answered.answered)
        return;
    answered.answered = picture.number;
    if (picture.number > answered.last)
    {
        answered.last = picture.number;
        answered.asked = {picture.number, picture.photo_number, picture.geometry, picture.render};
    }
    answered.waiting = std::move(picture);
}

void Comparison::finish(Side side, PictureRequests & requests)
{
    PictureRequest better = half(side).asked;
    better.number = requests.nextFinished();
    better.render.may_be_unfinished = false;
    request(side, std::move(better));
}

bool Comparison::isWaiting() const
{
    return std::ranges::any_of(m_halves, [](const Half & half) { return half.answered < half.quick; });
}

bool Comparison::isBusy() const
{
    return std::ranges::any_of(m_halves, [](const Half & half) { return half.answered < half.last || half.waiting; });
}

void Comparison::collect()
{
    for (const Side side : {Side::Edited, Side::Before})
        if (std::optional<FinishedPicture> picture = half(side).source->take())
            put(side, std::move(*picture));
}

bool Comparison::isReady() const
{
    if (std::ranges::any_of(m_halves, [](const Half & half) { return half.waiting && !half.waiting->picture; }))
        return true;
    const auto & edited = m_halves[0].newest(), & before = m_halves[1].newest();
    return (m_halves[0].waiting || m_halves[1].waiting) && edited && before && showTheSamePart(*edited, *before);
}

Comparison::Pair Comparison::take()
{
    return {takeFrom(half(Side::Edited)), takeFrom(half(Side::Before))};
}

Comparison::Half & Comparison::half(Side side)
{
    return m_halves[size_t(side)];
}

std::optional<FinishedPicture> Comparison::takeFrom(Half & half)
{
    std::optional<FinishedPicture> picture = std::exchange(half.waiting, std::nullopt);
    if (!picture)
        return picture;
    half.shown = FinishedPicture{picture->number, picture->photo_number, picture->geometry, picture->render,
        gpu::Picture(), picture->statistics, picture->has_detail, picture->detail_skipped, picture->fringes_missing};
    if (isOnGraphicsChip(*picture))
        half.shown->picture = std::get<std::shared_ptr<gpu::DisplayPicture>>(*picture->picture);
    return picture;
}
}
