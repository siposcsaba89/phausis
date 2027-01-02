#include "app/picture_flow.h"

#include <utility>
#include <log/log.h>
#include <model/geometry.h>
#include "logic/messages.h"
#include "system/system.h"

namespace desktop
{
namespace
{
/// In dp. A layout can say others.
constexpr float CROP_MARGIN = 14.0f; /// around the photo, for the handles
constexpr float REACH = 12.0f; /// from the pointer to a frame or a circle
constexpr float LINE_MARGIN = 17.0f; /// the handle of the comparison stays on the photo
}

PictureFlow::PictureFlow(Parts parts, Callbacks callbacks) :
    m_graphics(parts.graphics), m_ui(parts.ui), m_editor(parts.editor), m_view(parts.view), m_crop(parts.crop),
    m_spots(parts.spots), m_gradients(parts.gradients), m_curve(parts.curve), m_counts(parts.counts), m_map(parts.map),
    m_callbacks(std::move(callbacks)),
    m_pictures(parts.renderer, m_callbacks.on_ready),
    m_jpegs(m_graphics.device(), std::move(parts.source), m_pictures.answers()),
    m_tones(parts.renderer, m_callbacks.on_ready),
    m_whole(parts.renderer, m_callbacks.on_ready),
    m_comparison(parts.renderer, m_pictures, m_callbacks.on_ready)
{
}

void PictureFlow::addActions(Actions & actions)
{
    actions.add("count_visible", {.run = [this] {
            m_counts.toggleArea();
            showCounts();
        },
        .is_on = [this] { return m_counts.area() == CountedArea::VisiblePart; }});
    actions.add("toggle_map", {.run = [this] { m_map.turnOn(!m_map.isOn()); },
        .is_on = [this] { return m_map.isOn(); },
        .is_enabled = [this] { return m_view.region() != model::Rect(); }});
}

void PictureFlow::startPhoto()
{
    leavePhoto();
    m_counts.clear();
    m_fringes_missing = false;
    m_curve_inputs.reset();
    m_ui.placePicture({});
    showCounts();
}

void PictureFlow::leavePhoto()
{
    stopComparison();
    m_before.reset();
    m_kept.reset();
}

void PictureFlow::startTool()
{
    m_crop_picture = {};
}

void PictureFlow::loadAgain()
{
    m_requests.askAgain();
}

void PictureFlow::loadBehindPicture()
{
    const core::Document * document = m_editor.document();
    if (!document || document->isOnlyShown() || m_comparison.isOn() || !showsPhoto() || m_shown.number != m_requests.last())
        return;
    m_asked.number = m_requests.nextFinished();
    m_asked.render.may_be_unfinished = false;
    m_pictures.request(m_asked);
}

bool PictureFlow::requestPicture(Tool tool, bool is_dragged)
{
    const core::Document * document = m_editor.document();
    if (!document || m_view.canvas().width <= 0 || m_view.canvas().height <= 0)
        return false;
    if (document->isOnlyShown())
        return requestJpeg(*document);
    std::shared_ptr<const model::EditState> state = pictureState();
    m_image_geometry = model::geometryOf(document->info(), *state);
    m_crop_view.reset();
    if (tool == Tool::Crop)
    {
        m_crop.setCanvas(m_view.canvas(), m_ui.length("crop_margin", CROP_MARGIN), m_ui.length("crop_reach", REACH));
        m_crop_view = m_crop.view();
        m_ui.showCrop(m_crop.frame(), m_crop.isDragging() || m_editor.isChanging());
        model::EditState whole = *state;
        whole.framing = wholePhoto(m_image_geometry).framing;
        state = std::make_shared<const model::EditState>(std::move(whole));
        if (!m_editor.isChanging() || m_crop_picture == model::Size())
            m_crop_picture = m_crop.pictureSize();
    }
    else
        m_view.setPhotoSize(document->imageSize(*state));
    m_spots.setCanvas(m_view.place({}), m_ui.length("spot_reach", REACH));
    m_ui.showSpots(tool == Tool::Spots ? m_spots.marks() : std::vector<SpotMark>());
    m_gradients.setCanvas(m_view.place({}), m_ui.length("gradient_reach", REACH));
    m_ui.showGradients(tool == Tool::Gradients ? m_gradients.marks() : std::vector<GradientMark>());
    model::RenderRequest request = document->renderRequest(state);
    request.region = m_crop_view ? model::Rect() : m_view.region();
    const bool is_moving = m_editor.isChanging() || m_view.isMoving() || is_dragged;
    m_moving_size.setMoving(is_moving);
    request.output_size = pictureSize(m_crop_view ? m_crop_picture : m_view.size(), m_pictures.cost(), is_moving,
        m_moving_size.mostPixels());
    const bool toggled = std::exchange(m_before_toggled, false);
    if (m_comparison.isOn())
        return requestPair(*document, std::move(request), is_dragged);
    const std::optional<uint64_t> number = m_requests.next(m_editor.photoNumber(), request);
    if (!number)
        return false;
    request.may_be_unfinished = true;
    m_asked = {*number, m_editor.photoNumber(), model::geometryOf(document->info(), *state), std::move(request)};
    if (m_kept && asksForSame(m_kept->render, m_asked.render))
    {
        m_kept->number = *number;
        m_pictures.reuse(std::move(*std::exchange(m_kept, m_on_screen)));
        return true;
    }
    if (toggled)
        m_kept = m_on_screen;
    else if (m_kept && (m_kept->render.region != m_asked.render.region ||
        m_kept->render.output_size != m_asked.render.output_size))
        m_kept.reset();
    m_pictures.request(m_asked);
    return true;
}

bool PictureFlow::requestPair(const core::Document & document, model::RenderRequest edited, bool is_dragged)
{
    m_comparison.collect();
    if (m_comparison.isWaiting())
    {
        m_pair_is_outdated = true;
        return false;
    }
    m_pair_is_outdated = false;
    model::RenderRequest before = document.renderRequest(stateBefore());
    before.region = edited.region;
    before.output_size = pictureSize(m_view.size(), m_pictures.cost(), m_view.isMoving() || is_dragged,
        m_moving_size.mostPixels());
    m_comparison.prepare(edited, before);
    bool is_asked = false;
    const auto ask = [&](gpu::PictureSide side, PictureRequests & requests, model::RenderRequest request) {
        const std::optional<uint64_t> number = requests.next(m_editor.photoNumber(), request);
        if (!number)
            return;
        request.may_be_unfinished = true;
        PictureRequest asked{*number, m_editor.photoNumber(), m_image_geometry, std::move(request)};
        if (side == gpu::PictureSide::Edited)
            m_asked = asked;
        is_asked = true;
        for (const auto & known : {m_on_screen, m_kept})
            if (known && known->photo_number == asked.photo_number && asksForSame(known->render, asked.render))
            {
                FinishedPicture picture = *known;
                picture.number = *number;
                return m_comparison.put(side, std::move(picture));
            }
        m_comparison.request(side, std::move(asked));
    };
    ask(gpu::PictureSide::Edited, m_requests, std::move(edited));
    ask(gpu::PictureSide::Before, m_comparison.requestsBefore(), std::move(before));
    m_on_screen.reset();
    m_kept.reset();
    return is_asked;
}

bool PictureFlow::requestJpeg(const core::Document & document)
{
    m_image_geometry = document.geometry();
    m_crop_view.reset();
    model::RenderRequest request = document.renderRequest(document.state());
    request.output_size = document.imageSize();
    const std::optional<uint64_t> number = m_requests.next(m_editor.photoNumber(), request);
    if (!number)
        return false;
    request.output_size = m_view.size();
    request.may_be_unfinished = true;
    m_asked = {*number, m_editor.photoNumber(), document.geometry(), std::move(request)};
    m_jpegs.request(m_asked, document.photo(), document.info());
    return true;
}

void PictureFlow::requestSmallPictures(Tool tool, bool is_dragged)
{
    const core::Document * document = m_editor.document();
    if (!document || document->isOnlyShown())
        return;
    requestTones(*document, is_dragged);
    if (tool != Tool::Crop && m_view.region() != model::Rect())
        requestWhole(*document);
}

void PictureFlow::requestTones(const core::Document & document, bool is_dragged)
{
    if (m_view.isMoving() || is_dragged || !showsBefore(m_curve.background()) || !m_ui.isCurveVisible())
        return;
    const bool counts_whole = m_counts.area() == CountedArea::WholePhoto;
    model::RenderRequest request = document.renderRequest(pictureState());
    request.region = counts_whole ? model::Rect() : m_view.region();
    request.output_size = counts_whole ? document.imageSize(*request.state) : m_view.size();
    m_tones.request(m_editor.photoNumber(), std::move(request));
}

void PictureFlow::requestWhole(const core::Document & document)
{
    model::RenderRequest look = document.renderRequest(pictureState());
    const model::Size photo = document.imageSize(*look.state);
    const bool is_rough = m_editor.isChanging();
    if (m_counts.needsWhole(look, is_rough) || !m_whole.hasNewest(m_editor.photoNumber(), look, is_rough))
        m_whole.request(m_editor.photoNumber(), m_image_geometry, photo, std::move(look), is_rough);
}

void PictureFlow::takeSmallPictures()
{
    if (auto whole = m_whole.take(); whole && whole->photo_number == m_editor.photoNumber() && whole->picture)
    {
        if (whole->statistics)
            m_counts.addSmall(whole->render, *whole->statistics, WholePicture::isRough(whole->render));
        showCounts();
        m_callbacks.on_shown();
        if (const auto shown = m_graphics.show(std::move(*whole->picture), gpu::PictureSide::Map); !shown)
            m_editor.showNotice(couldNotShow(shown.error()));
        m_ui.placeBehind(outlineBehind());
        placeMap();
    }
    if (const auto tones = m_tones.take(); tones && tones->photo_number == m_editor.photoNumber())
    {
        m_curve_inputs = tones->line;
        showTones();
    }
}

void PictureFlow::showCounts()
{
    m_ui.showHistogram(m_counts.current().transform(shapeOf));
    showTones();
}

void PictureFlow::showTones()
{
    const CurveBackground background = m_curve.background();
    std::optional<HistogramLine> after;
    if (showsAfter(background) && m_counts.current())
        after = lineOf(*m_counts.current());
    m_ui.showTones(showsBefore(background) ? m_curve_inputs : std::nullopt, after);
}

bool PictureFlow::hasNewPicture()
{
    if (!m_comparison.isOn())
        return m_pictures.hasPicture() || m_late_picture;
    m_comparison.collect();
    return m_comparison.isReady();
}

void PictureFlow::takePicture()
{
    if (m_comparison.isOn())
        takePair();
    else
    {
        std::optional<FinishedPicture> finished = m_pictures.take();
        std::optional<FinishedPicture> late = std::exchange(m_late_picture, std::nullopt);
        if (!finished)
            finished = std::move(late);
        if (finished && finished->photo_number == m_editor.photoNumber())
        {
            measure(*finished);
            const bool can_be_kept = finished->picture &&
                std::holds_alternative<std::shared_ptr<gpu::DisplayPicture>>(*finished->picture);
            m_on_screen = can_be_kept ? finished : std::nullopt;
            if (showPicture(*finished, gpu::PictureSide::Edited) && !finished->has_detail &&
                finished->number == m_requests.last())
            {
                m_asked.number = m_requests.nextFinished();
                m_asked.render.may_be_unfinished = false;
                if (const core::Document * document = m_editor.document(); document && document->isOnlyShown())
                    m_jpegs.request(m_asked, document->photo(), document->info());
                else
                    m_pictures.request(m_asked);
            }
        }
    }
    placePicture();
}

void PictureFlow::measure(FinishedPicture & picture)
{
    const std::optional<PictureTime> time = std::exchange(picture.time, std::nullopt);
    if (!time)
        return;
    const double before = m_moving_size.mostPixels();
    m_moving_size.add(picture.render, *time);
    if (const double most = m_moving_size.mostPixels(); most != before)
        logging::info("A picture took {:.0f} ms, so moving ones have at most {:.2f} megapixels", time->ms, most / 1e6);
}

void PictureFlow::takePair()
{
    if (!m_comparison.isReady())
        return;
    Comparison::Pair pair = m_comparison.take();
    for (auto * picture : {&pair.edited, &pair.before})
    {
        const bool is_edited = picture == &pair.edited;
        const gpu::PictureSide side = is_edited ? gpu::PictureSide::Edited : gpu::PictureSide::Before;
        if (!*picture)
            continue;
        if (!showPicture(**picture, side))
            return stopComparison();
        PictureRequests & requests = is_edited ? m_requests : m_comparison.requestsBefore();
        if (!(*picture)->has_detail && (*picture)->number == requests.last())
            m_comparison.finish(side, requests);
    }
    if (m_pair_is_outdated)
        m_callbacks.on_change(DrawReason::Zoom);
}

bool PictureFlow::showPicture(FinishedPicture & picture, gpu::PictureSide side)
{
    const bool is_edited = side == gpu::PictureSide::Edited;
    if (m_shown.photo_number != picture.photo_number)
        m_shown.region.reset();
    if (is_edited)
        m_shown.number = picture.number;
    m_shown.photo_number = picture.photo_number;
    const model::Result<void> shown = picture.picture ? m_graphics.show(std::move(*picture.picture), side) :
        std::unexpected(picture.picture.error());
    if (!shown)
    {
        m_editor.showNotice(couldNotShow(shown.error()));
        return false;
    }
    m_shown.region = picture.render.region;
    m_shown.geometry = picture.geometry;
    if (is_edited)
    {
        m_counts.addShown(picture.render, picture.statistics);
        if (!m_before)
            m_fringes_missing = picture.fringes_missing;
        showCounts();
    }
    if (picture.detail_skipped && std::exchange(m_told_detail_skipped, picture.photo_number) != picture.photo_number)
        m_editor.showNotice(detailSkipped());
    m_callbacks.on_shown();
    if (m_first_picture == 0.0)
    {
        m_first_picture = system::millisecondsSinceStart();
        logging::info("First picture after {:.0f} ms", m_first_picture);
    }
    return true;
}

void PictureFlow::placePicture()
{
    m_ui.placePicture(pictureOutline());
    m_ui.placeBehind(outlineBehind());
    placeMap();
    if (!m_comparison.isShown())
        return m_ui.splitPicture(std::nullopt);
    CompareLine & line = m_comparison.line();
    line.setRoom(visiblePart(m_view.place({}), m_view.canvas()), m_ui.length("line_margin", LINE_MARGIN));
    m_ui.splitPicture(Ui::Split{line.room(), line.position(), line.isDragging()});
}

void PictureFlow::placeMap()
{
    const std::optional<PixelRect> place = m_crop_view ? std::nullopt : m_map.place();
    const core::Document * document = m_editor.document();
    const bool is_jpeg = document && document->isOnlyShown();
    const WholePicture::Newest * small = m_whole.newest(m_editor.photoNumber());
    if (!place || (is_jpeg ? !showsPhoto() : !small))
        return m_ui.map().show(std::nullopt);
    const PixelRect inside{0.0f, 0.0f, place->width, place->height};
    m_ui.map().show(MapView::Content{*place, m_map.frame(),
        is_jpeg ? outlineOf(inside) : outlineOf(small->geometry, model::Rect(), viewIn(m_image_geometry, inside), true),
        &m_graphics.picture(is_jpeg ? gpu::PictureSide::Edited : gpu::PictureSide::Map),
        is_jpeg ? model::Size() : small->render.output_size});
}

std::shared_ptr<const model::EditState> PictureFlow::pictureState() const
{
    return m_before ? m_before->state : m_editor.shownState();
}

std::shared_ptr<const model::EditState> PictureFlow::stateBefore() const
{
    const core::Document * document = m_editor.document();
    if (!document)
        return nullptr;
    model::EditState state = *document->history().entries().front().state;
    state.framing = m_editor.shownState()->framing;
    return std::make_shared<const model::EditState>(std::move(state));
}

bool PictureFlow::isEdited() const
{
    const std::shared_ptr<const model::EditState> before = stateBefore();
    return before && *before != *m_editor.shownState();
}

void PictureFlow::toggleBefore()
{
    stopComparison();
    if (m_before)
        m_before.reset();
    else if (const auto state = stateBefore(); state && *state != *m_editor.shownState())
        m_before = Before{state, m_editor.document()->revision()};
    m_before_toggled = true;
}

void PictureFlow::toggleComparison()
{
    if (m_comparison.isOn())
        return stopComparison();
    const auto state = stateBefore();
    if (!state || *state == *m_editor.shownState())
        return;
    m_before.reset();
    m_comparison.start(m_requests.last());
    m_requests.askAgain();
}

void PictureFlow::stopComparison()
{
    if (!m_comparison.isOn())
        return;
    Comparison::Left left = m_comparison.stop();
    m_on_screen = std::move(left.edited);
    m_kept = std::move(left.before);
    m_late_picture = std::move(left.late);
    m_pair_is_outdated = false;
    if (const auto hidden = m_graphics.hide(gpu::PictureSide::Before); !hidden)
        m_callbacks.fail(hidden.error());
    m_callbacks.on_change(DrawReason::Picture);
}

void PictureFlow::updateBefore(bool in_gallery, Tool tool)
{
    const core::Document * document = m_editor.document();
    if (in_gallery || !document || tool != Tool::None)
        stopComparison();
    if (m_before && (in_gallery || !document || document->revision() != m_before->revision || m_editor.isChanging() ||
        tool != Tool::None))
    {
        m_before.reset();
        m_before_toggled = true;
    }
}

PictureOutline PictureFlow::pictureOutline() const
{
    if (!showsPhoto())
        return {};
    if (m_crop_view)
        return outlineOf(m_shown.geometry, *m_shown.region, *m_crop_view, false);
    if (m_shown.geometry == m_image_geometry)
        return outlineOf(m_view.place(*m_shown.region));
    return outlineOf(m_shown.geometry, *m_shown.region, viewIn(m_image_geometry, m_view.place({})), true);
}

PictureOutline PictureFlow::outlineBehind() const
{
    const WholePicture::Newest * small = m_whole.newest(m_editor.photoNumber());
    if (!small || !showsPhoto() || m_crop_view || m_comparison.isShown() || *m_shown.region == model::Rect())
        return {};
    return outlineOf(small->geometry, model::Rect(), viewIn(m_image_geometry, m_view.place({})), true);
}

bool PictureFlow::hasSmallPictures() const
{
    return m_tones.hasTones() || m_whole.hasPicture();
}

void PictureFlow::showAgain()
{
    showCounts();
    placePicture();
}

bool PictureFlow::isUnedited() const
{
    return m_before.has_value();
}

bool PictureFlow::isWaiting() const
{
    return m_pictures.hasPicture() || m_late_picture || m_pair_is_outdated;
}

bool PictureFlow::showsLastRequest() const
{
    return m_shown.number == m_requests.last() && !m_tones.isBusy() && !m_whole.isBusy() && !(m_comparison.isOn() && m_comparison.isBusy()) &&
        m_shown.photo_number == m_editor.photoNumber();
}

bool PictureFlow::showsPhoto() const
{
    return m_shown.region && m_shown.photo_number == m_editor.photoNumber();
}

bool PictureFlow::hasGeometry(const color::Geometry & geometry) const
{
    return m_shown.geometry == geometry && m_image_geometry == geometry;
}

Comparison & PictureFlow::comparison()
{
    return m_comparison;
}

const Comparison & PictureFlow::comparison() const
{
    return m_comparison;
}

bool PictureFlow::isMissingFringes() const
{
    return m_fringes_missing;
}

uint64_t PictureFlow::shownPicture() const
{
    return m_shown.number;
}

uint64_t PictureFlow::requestedPicture() const
{
    return m_requests.last();
}

double PictureFlow::firstPictureTime() const
{
    return m_first_picture;
}
}
