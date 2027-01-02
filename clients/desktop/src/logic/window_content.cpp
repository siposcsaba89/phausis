#include "logic/window_content.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <utility>
#include <core/file_system.h>
#include "logic/histogram.h"
#include "logic/history_list.h"
#include "logic/messages.h"

namespace desktop
{
namespace
{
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
    if (!gallery.tiles().empty())
        content.empty_gallery.clear();
    else if (all == 0 && !gallery.isListing())
        content.empty_gallery = "photos";
    else if (all > 0 && shown == 0)
    {
        content.empty_gallery = "found";
        content.not_found = gallery.filter().isEmpty() ? texts("gallery.not_found", {{"text", gallery.searchText()}}) :
            texts("gallery.nothing_fits");
    }
    content.is_reading = gallery.isReadingInside();
    if (gallery.isStopped() || (content.is_reading && gallery.readFolderCount() > 0))
        content.reading_text = std::format("{}{} \u00B7 {}", gallery.isStopped() ? texts("gallery.not_complete") + " \u00B7 " : "",
            texts.counted("gallery.folders_read", gallery.readFolderCount()), texts.counted("gallery.photos_found", all));
    if (const int position = gallery.positionOf(gallery.current()); position >= 0)
        content.position = std::format("{} / {}", texts.count(uint64_t(position) + 1), texts.count(gallery.entries().size()));
    content.selects_several = gallery.selectedCount() > 1;
    if (content.selects_several)
        content.selection = texts.counted("gallery.selected", gallery.selectedCount());
}
}

void splitSections(WindowContent & content)
{
    const auto section = std::ranges::find(content.sections, CURVE_SECTION, &ControlSection::id);
    content.curve = std::move(section->controls.front());
    section->controls.clear();
    content.curve_section = std::move(*section);
    content.sections_below.assign(std::make_move_iterator(section + 1), std::make_move_iterator(content.sections.end()));
    content.sections.erase(section, content.sections.end());
    content.profile_changed = content.sections.front().changed;
}

void describeGroup(WindowContent & content, std::string_view id)
{
    if (id == CURVE_SECTION)
        content.group = content.curve_section;
    for (const auto * sections : {&content.sections, &content.sections_below})
        if (const auto section = std::ranges::find(*sections, id, &ControlSection::id); section != sections->end())
            content.group = *section;
    if (id == COLOUR_SECTION)
        content.group.changed |= content.profile_changed;
}

Control controlNamed(const WindowContent & content, std::string_view name)
{
    if (!name.empty() && name == content.angle.name)
        return content.angle;
    for (const auto * sections : {&content.sections, &content.sections_below})
        for (const ControlSection & section : *sections)
            if (const auto control = std::ranges::find(section.controls, name, &Control::name); control != section.controls.end())
                return *control;
    if (const auto control = std::ranges::find(content.gradient.controls, name, &Control::name); control != content.gradient.controls.end())
        return *control;
    return {};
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
    const auto label = [&](std::optional<model::ParamId> setting) {
        return setting ? settingLabel(texts, *core::findParam(*setting)) : std::string();
    };
    content.undo_hint = texts("history.undo", {{"step", label(tool.undoSetting())}});
    content.redo_hint = texts("history.redo", {{"step", label(tool.redoSetting())}});
}

void describeGradients(WindowContent & content, const Texts & texts, const Editor & editor, const GradientTool & tool)
{
    const size_t count = editor.shownState()->local_adjustments.size();
    content.gradient_count = texts.counted("gradients.count", count);
    content.gradients_changed = count > 0;
    const model::LocalAdjustment * selected = content.tool == Tool::Gradients ? tool.selectedGradient() : nullptr;
    if (selected)
        content.gradient = {.id = std::holds_alternative<model::LinearShape>(selected->shape) ? "linear" : "radial",
            .controls = describeLocalControls(texts, *selected)};
}

std::optional<CropRatio> findCropRatio(std::string_view name)
{
    for (const auto & [ratio_name, ratio] : RATIOS)
        if (ratio_name == name)
            return ratio;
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
    const std::vector<std::string> & folded, const SectionOrder & order)
{
    WindowContent content;
    describeGallery(content, texts, gallery);
    const core::Document * document = editor.document();
    const std::shared_ptr<const model::EditState> shown = editor.shownState();
    const bool is_jpeg = document && document->isOnlyShown();
    content.sections = describeControls(texts, is_jpeg ? nullptr : document, is_jpeg ? nullptr : shown.get(), folded, order);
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
    content.can_change = document->checkEditable().has_value();
    content.can_mark = save_state != SaveState::ViewOnly;
    content.is_jpeg = is_jpeg;
    const size_t position = document->history().position();
    content.undo_hint = texts("history.undo", {{"step", editor.undoStep() ? stepText(texts, *document, position) : std::string()}});
    content.redo_hint = texts("history.redo", {{"step", editor.redoStep() ? stepText(texts, *document, position + 1) : std::string()}});
    content.rating = document->mark().rating;
    content.zoom_text = texts.percent(view.zoom() * 100.0);
    return content;
}
}
