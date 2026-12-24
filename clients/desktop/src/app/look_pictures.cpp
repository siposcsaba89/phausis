#include "app/look_pictures.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <core/document.h>
#include "app/dialogs.h"
#include "logic/log_error.h"

namespace desktop
{
namespace
{
// As in dialogs.rcss.
constexpr float WIDTH = 413.0f; /// dp
constexpr float HEIGHT = 260.0f;
constexpr float WINDOW_SHARE = 0.28f;

model::Size fitInto(model::Size photo, float width, float height)
{
    const float scale = std::min({width / float(photo.width), height / float(photo.height), 1.0f});
    return {std::max(int32_t(std::lround(float(photo.width) * scale)), 1), std::max(int32_t(std::lround(float(photo.height) * scale)), 1)};
}

model::Size sizeOf(const gpu::Picture & picture, model::Size asked)
{
    const auto * photo = std::get_if<std::shared_ptr<gpu::PhotoTexture>>(&picture);
    return photo ? (*photo)->size() : asked;
}
}

LookPictures::LookPictures(const Shared & shared, gpu::Graphics & graphics) :
    m_shared(shared),
    m_graphics(graphics),
    m_look(shared.workspace.services().renderer,
        [ready = shared.workspace.onMainThread<bool>(m_alive.guard([this](bool) {
            if (auto picture = m_look.take())
                take(std::move(*picture), gpu::PictureSide::DialogLower, m_look_size);
        }))] { ready(true); }, model::ViewId{5}),
    m_camera(graphics.device(), shared.workspace.services().source,
        shared.workspace.onMainThread<FinishedPicture>(m_alive.guard([this](FinishedPicture picture) {
            take(std::move(picture), gpu::PictureSide::DialogUpper, m_camera_size);
        })))
{
}

void LookPictures::show(const model::PhotoId & photo, const color::ProfileId & look)
{
    hide();
    m_shared.workspace.submit({photo}, m_alive.guard([this, look, number = m_number](core::Command & command) {
        if (number == m_number)
            request(command.document(), look);
        command.finish(core::CommandResult{});
    }), [](const model::Result<core::CommandResult> & done) {
        if (!done)
            logError("The example photo was not opened", done.error());
    });
}

void LookPictures::request(const core::Document & document, const color::ProfileId & look)
{
    model::EditState state = *document.history().entries().front().state;
    state.profile = look;
    PictureRequest asked{m_number, m_number, document.geometry(), document.renderRequest(
        std::make_shared<const model::EditState>(std::move(state)))};
    const Rml::Context & window = *m_shared.dialogs.document().GetContext();
    const float dp = window.GetDensityIndependentPixelRatio();
    asked.render.output_size = fitInto(document.imageSize(*asked.render.state), WIDTH * dp,
        std::min(HEIGHT * dp, WINDOW_SHARE * float(window.GetDimensions().y)));
    PictureRequest camera = asked;
    camera.render.may_be_unfinished = true;
    m_look.request(std::move(asked));
    m_camera.request(std::move(camera), document.photo(), document.info());
}

void LookPictures::take(FinishedPicture picture, gpu::PictureSide side, model::Size & size)
{
    if (picture.number != m_number)
        return;
    if (!picture.picture)
        return logError("The example photo was not drawn", picture.picture.error());
    const model::Size shown_size = sizeOf(*picture.picture, picture.render.output_size);
    if (const auto shown = m_graphics.show(std::move(*picture.picture), side); !shown)
        return logError("The example photo was not shown", shown.error());
    size = shown_size;
    m_shared.redraw();
}

void LookPictures::hide()
{
    ++m_number;
    m_camera_size = m_look_size = {};
    for (const gpu::PictureSide side : {gpu::PictureSide::DialogUpper, gpu::PictureSide::DialogLower})
        if (const auto hidden = m_graphics.hide(side); !hidden)
            logError("The example photo was not hidden", hidden.error());
}

DialogPictures LookPictures::describe(const Texts & texts) const
{
    return {{texts("look.camera_picture"), m_camera_size}, {texts("look.new_look"), m_look_size}};
}
}
