#include "app/rendered_photo.h"

#include <utility>
#include <core/document.h>
#include "logic/log_error.h"

namespace desktop
{
namespace
{
constexpr model::ViewId LARGE_VIEW{6};
}

RenderedPhoto::RenderedPhoto(const Shared & shared, std::function<void()> on_ready) :
    m_shared(shared), m_source(shared.workspace.services().renderer, std::move(on_ready), LARGE_VIEW)
{
}

void RenderedPhoto::open(const model::PhotoId & photo, int version)
{
    if (m_key && m_key->photo == photo && m_key->version == version)
        return;
    close();
    m_key = Key{photo, version};
    m_shared.workspace.submit({photo}, m_alive.guard([this, number = m_number](core::Command & command) {
        const core::Document & document = command.document();
        if (number == m_number && document.isOnlyShown())
            m_has_failed = true;
        else if (number == m_number)
            m_opened = Opened{document.geometry(), document.imageSize(), document.renderRequest(document.state())};
        command.finish(core::CommandResult{});
    }), m_alive.guard([this, number = m_number](const model::Result<core::CommandResult> & done) {
        if (number != m_number)
            return;
        if (!done)
        {
            m_has_failed = true;
            logError("The large photo was not opened", done.error());
        }
        m_shared.redraw();
    }));
}

void RenderedPhoto::close()
{
    ++m_number;
    m_key.reset();
    m_opened.reset();
    m_has_failed = false;
    m_taken = m_requests.last();
}

std::optional<model::Size> RenderedPhoto::size() const
{
    return m_opened ? std::optional(m_opened->size) : std::nullopt;
}

void RenderedPhoto::request(const View & view)
{
    if (!m_opened || m_has_failed)
        return;
    model::RenderRequest render = m_opened->look;
    render.region = view.region();
    render.output_size = view.size();
    const std::optional<uint64_t> number = m_requests.next(m_number, render);
    if (!number)
        return;
    render.may_be_unfinished = true;
    m_asked = {*number, m_number, m_opened->geometry, std::move(render)};
    m_source.request(m_asked);
}

std::optional<FinishedPicture> RenderedPhoto::take()
{
    std::optional<FinishedPicture> picture = m_source.take();
    if (!picture || picture->photo_number != m_number)
        return std::nullopt;
    m_taken = picture->number;
    if (!picture->picture)
    {
        m_has_failed = true;
        logError("The large photo was not drawn", picture->picture.error());
        return std::nullopt;
    }
    if (!picture->has_detail && picture->number == m_requests.last())
    {
        m_asked.number = m_requests.nextFinished();
        m_asked.render.may_be_unfinished = false;
        m_source.request(m_asked);
    }
    return picture;
}

bool RenderedPhoto::hasPicture() const
{
    return m_source.hasPicture();
}

bool RenderedPhoto::isIdle() const
{
    return !m_key || m_has_failed || (m_opened && m_taken >= m_requests.last());
}
}
