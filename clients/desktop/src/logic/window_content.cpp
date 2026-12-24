#include "logic/window_content.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>
#include <core/file_system.h>
#include "logic/histogram.h"
#include "logic/messages.h"

namespace desktop
{
namespace
{
constexpr std::pair<std::string_view, UiAction> ACTIONS[] = {
    {"open_folder", UiAction::OpenFolder},
    {"open_photo", UiAction::OpenPhoto},
    {"show_gallery", UiAction::ShowGallery},
    {"show_editor", UiAction::ShowEditor},
    {"previous", UiAction::Previous},
    {"next", UiAction::Next},
    {"toggle_pick", UiAction::TogglePick},
    {"toggle_reject", UiAction::ToggleReject},
    {"reverse_order", UiAction::ReverseOrder},
    {"measure_sharpness", UiAction::MeasureSharpness},
    {"stop_measuring", UiAction::StopMeasuring},
    {"show_folder", UiAction::ShowFolder},
    {"show_all", UiAction::ShowAll},
    {"filter_picked", UiAction::FilterPicked},
    {"filter_unflagged", UiAction::FilterUnflagged},
    {"filter_rejected", UiAction::FilterRejected},
    {"clear_filter", UiAction::ClearFilter},
    {"toggle_folders", UiAction::ToggleFolders},
    {"toggle_subfolders", UiAction::ToggleSubfolders},
    {"toggle_info", UiAction::ToggleInfo},
    {"clear_search", UiAction::ClearSearch},
    {"copy_settings", UiAction::CopySettings},
    {"paste_settings", UiAction::PasteSettings},
    {"clear_selection", UiAction::ClearSelection},
    {"undo", UiAction::Undo},
    {"redo", UiAction::Redo},
    {"reset_all", UiAction::ResetAll},
    {"dismiss_notice", UiAction::DismissNotice},
    {"zoom_fit", UiAction::ZoomFit},
    {"zoom_full", UiAction::ZoomFull},
    {"mark_clipping", UiAction::MarkClipping},
    {"show_before", UiAction::ShowBefore},
    {"compare", UiAction::Compare},
    {"adjust", UiAction::Adjust},
    {"crop", UiAction::Crop},
    {"turn_left", UiAction::TurnLeft},
    {"turn_right", UiAction::TurnRight},
    {"swap_crop_sides", UiAction::SwapCropSides},
    {"reset_crop", UiAction::ResetCrop},
    {"cancel_crop", UiAction::CancelCrop},
    {"finish_crop", UiAction::FinishCrop},
    {"spots", UiAction::Spots},
    {"toggle_circles", UiAction::ToggleCircles},
    {"remove_spot", UiAction::RemoveSpot},
    {"pick_white_balance", UiAction::PickWhiteBalance},
    {"auto_white_balance", UiAction::AutoWhiteBalance},
    {"export", UiAction::Export},
    {"import", UiAction::Import},
    {"minimise", UiAction::Minimise},
    {"maximise", UiAction::Maximise},
    {"close", UiAction::Close},
};

constexpr std::pair<std::string_view, CropRatio> RATIOS[] = {
    {"free", CropRatio::Free},
    {"original", CropRatio::Original},
    {"1:1", CropRatio::Square},
    {"3:2", CropRatio::ThreeToTwo},
    {"4:3", CropRatio::FourToThree},
    {"16:9", CropRatio::SixteenToNine},
};

std::string textOf(const Texts & texts, SaveState state)
{
    switch (state)
    {
    case SaveState::NoEdits: return {};
    case SaveState::Waiting: return texts("save.waiting");
    case SaveState::Saved: return texts("save.saved");
    case SaveState::Failed: return texts("save.failed");
    case SaveState::ViewOnly: return texts("save.view_only");
    }
    return {};
}

void takeCurve(WindowContent & content)
{
    const auto section = std::ranges::find(content.sections, CURVE_SECTION, &ControlSection::id);
    content.curve = std::move(section->controls.front());
    section->controls.clear();
    content.curve_section = std::move(*section);
    content.sections.erase(section);
}

void describeGallery(WindowContent & content, const Texts & texts, const Gallery & gallery)
{
    content.search_text = gallery.searchText();
    content.descending = gallery.sorting().descending;
    if (!gallery.folder())
    {
        content.empty_gallery = "folder";
        return;
    }
    const size_t all = gallery.count();
    const size_t shown = gallery.shown().size();
    const std::filesystem::path & folder = *gallery.folder();
    content.folder_name = gallery.showsAll() ? texts("gallery.all_photos") : core::toUtf8(folder.has_filename() ? folder.filename() : folder);
    const bool is_chosen = !gallery.searchText().empty() || !gallery.filter().isEmpty();
    if (gallery.isListing())
        content.photo_count = texts.counted("gallery.searching", all);
    else if (gallery.unknownCount() > 0 && gallery.filter().needsDetails())
        content.photo_count = texts.counted("gallery.reading", all, {{"shown", texts.count(shown)}});
    else
        content.photo_count = is_chosen ? texts.counted("gallery.found", all, {{"shown", texts.count(shown)}}) :
            texts.counted("gallery.count", all);
    if (all == 0 && !gallery.isListing())
        content.empty_gallery = "photos";
    else if (all > 0 && shown == 0)
    {
        content.empty_gallery = "found";
        content.not_found = gallery.filter().isEmpty() ? texts("gallery.not_found", {{"text", gallery.searchText()}}) :
            texts("gallery.nothing_fits");
    }
    if (const int position = gallery.positionOf(gallery.current()); position >= 0)
        content.position = std::format("{} / {}", texts.count(uint64_t(position) + 1), texts.count(shown));
    if (gallery.selectedCount() > 1)
        content.selection = texts.counted("gallery.selected", gallery.selectedCount());
    content.has_previous = gallery.neighbour(-1).has_value();
    content.has_next = gallery.neighbour(1).has_value();
}
}

void describeCurve(WindowContent & content, const Texts & texts, const CurveTool & tool)
{
    content.curve_background = nameOf(tool.background());
    content.curve_shows_after = showsAfter(tool.background());
    const std::optional<size_t> selected = tool.selected();
    const CurvePoints points = tool.points();
    if (selected)
    {
        content.curve_input = texts.percent(points[*selected].x() * 100.0f);
        content.curve_output = texts.percent(points[*selected].y() * 100.0f);
    }
    for (const Eigen::Vector2f & point : points)
        content.curve_handles.push_back({point.x() * 100.0f, (1.0f - point.y()) * 100.0f,
            selected == content.curve_handles.size()});
}

void describeCrop(WindowContent & content, const Texts & texts, const Editor & editor, const CropTool & tool)
{
    const std::shared_ptr<const model::EditState> shown = editor.shownState();
    content.angle = describeControl(texts, *core::findParam(model::ParamId::angle), editor.document(), shown.get());
    for (const auto & [name, ratio] : RATIOS)
        content.crop_ratios.push_back({.name = std::string(name), .label = ratio == CropRatio::Free ? texts("crop.free") :
            ratio == CropRatio::Original ? texts("crop.original") : std::string(name), .chosen = ratio == tool.ratio()});
    if (!tool.isOpen())
        return;
    content.can_swap_crop = tool.ratio() != CropRatio::Square;
    content.can_reset_crop = tool.canReset();
    const auto label = [&](std::optional<model::ParamId> setting) {
        return setting ? settingLabel(texts, *core::findParam(*setting)) : std::string();
    };
    content.undo_label = label(tool.undoSetting());
    content.redo_label = label(tool.redoSetting());
    content.undo_hint = texts("history.undo", {{"step", content.undo_label}});
    content.redo_hint = texts("history.redo", {{"step", content.redo_label}});
}

void describeSpots(WindowContent & content, const Texts & texts, const Editor & editor, const SpotTool & tool)
{
    if (editor.document())
        content.spot_count = texts.counted("spots.count", editor.shownState()->spots.size());
    content.shows_circles = tool.showsCircles();
    content.can_remove_spot = tool.selected().has_value();
}

std::optional<CropRatio> findCropRatio(std::string_view name)
{
    for (const auto & [ratio_name, ratio] : RATIOS)
        if (ratio_name == name)
            return ratio;
    return std::nullopt;
}

std::optional<UiAction> findAction(std::string_view name)
{
    for (const auto & [action_name, action] : ACTIONS)
        if (action_name == name)
            return action;
    return std::nullopt;
}

void describeClipping(WindowContent & content, const Texts & texts, const model::RenderStatistics & statistics)
{
    const float shadows = blackShare(statistics);
    content.shadows_text = shareText(texts, shadows);
    content.highlights_text = shareText(texts, statistics.clipped_share);
    content.clips_shadows = shadows > 0.0f;
    content.clips_highlights = statistics.clipped_share > 0.0f;
}

model::Size photoSize(const core::Document & document)
{
    return document.imageSize();
}

WindowContent describeWindow(const Texts & texts, const Editor & editor, const View & view, const Gallery & gallery,
    const std::vector<std::string> & folded)
{
    WindowContent content;
    describeGallery(content, texts, gallery);
    const core::Document * document = editor.document();
    const std::shared_ptr<const model::EditState> shown = editor.shownState();
    const bool is_jpeg = document && document->isOnlyShown();
    content.sections = describeControls(texts, is_jpeg ? nullptr : document, is_jpeg ? nullptr : shown.get(), folded);
    takeCurve(content);
    if (!editor.opening().empty())
        content.opening = texts("editor.opening", {{"name", editor.opening()}});
    if (const Message notice = editor.notice())
        content.notice = notice(texts);
    if (!document)
        return content;

    content.has_photo = true;
    content.photo_name = fileName(document->photo());
    const model::Size size = document->imageSize(*shown);
    const std::string & camera = document->info().metadata.model;
    content.photo_details = std::format("{}{}{} \xC3\x97 {}", camera, camera.empty() ? "" : "  \xC2\xB7  ", size.width,
        size.height);
    const SaveState save_state = editor.saveState();
    content.save_text = textOf(texts, save_state);
    content.save_problem = save_state == SaveState::Failed;
    content.measuring = editor.isMeasuring();
    content.can_change = document->checkEditable().has_value();
    content.can_mark = save_state != SaveState::ViewOnly;
    content.is_jpeg = is_jpeg;
    content.undo_label = stepLabel(texts, editor.undoStep());
    content.redo_label = stepLabel(texts, editor.redoStep());
    content.undo_hint = texts("history.undo", {{"step", content.undo_label}});
    content.redo_hint = texts("history.redo", {{"step", content.redo_label}});
    content.rating = document->mark().rating;
    content.is_picked = document->mark().flag == core::Flag::Picked;
    content.is_rejected = document->mark().flag == core::Flag::Rejected;
    content.zoom_text = texts.percent(view.zoom() * 100.0);
    content.zoom_fit = view.isFit();
    content.zoom_full = !view.isFit() && std::abs(view.zoom() - 1.0) < 1e-6;
    return content;
}
}
