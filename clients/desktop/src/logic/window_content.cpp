#include "logic/window_content.h"

#include <array>
#include <cmath>
#include <format>
#include <utility>
#include "logic/messages.h"

namespace desktop
{
namespace
{
constexpr std::pair<std::string_view, UiAction> ACTIONS[] = {
    {"open", UiAction::Open},
    {"undo", UiAction::Undo},
    {"redo", UiAction::Redo},
    {"reset_all", UiAction::ResetAll},
    {"dismiss_notice", UiAction::DismissNotice},
    {"zoom_fit", UiAction::ZoomFit},
    {"zoom_full", UiAction::ZoomFull},
    {"minimise", UiAction::Minimise},
    {"maximise", UiAction::Maximise},
    {"close", UiAction::Close},
};

std::string textOf(SaveState state)
{
    switch (state)
    {
    case SaveState::NoEdits: return {};
    case SaveState::Waiting: return "Saving\xE2\x80\xA6";
    case SaveState::Saved: return "Saved";
    case SaveState::Failed: return "Not saved";
    case SaveState::ViewOnly: return "View only";
    }
    return {};
}
}

std::optional<UiAction> findAction(std::string_view name)
{
    for (const auto & [action_name, action] : ACTIONS)
        if (action_name == name)
            return action;
    return std::nullopt;
}

model::Size photoSize(const core::Document & document)
{
    const color::Rect2i & area = document.info().sensor.linearization.active_area;
    const Eigen::Vector2i size = document.geometry().imageSize({area.w, area.h});
    return {size.x(), size.y()};
}

WindowContent describeWindow(const Editor & editor, const View & view)
{
    WindowContent content;
    const core::Document * document = editor.document();
    const std::shared_ptr<const model::EditState> shown = editor.shownState();
    content.sections = describeControls(document, shown.get());
    content.opening = editor.opening();
    content.notice = editor.notice();
    if (!document)
        return content;

    content.has_photo = true;
    content.photo_name = fileName(document->photo());
    const model::Size size = photoSize(*document);
    content.photo_details = std::format("{}  \xC2\xB7  {} \xC3\x97 {}", document->info().metadata.model, size.width,
        size.height);
    const SaveState save_state = editor.saveState();
    content.save_text = textOf(save_state);
    content.save_problem = save_state == SaveState::Failed;
    content.can_change = save_state != SaveState::ViewOnly;
    content.undo_label = editor.undoLabel();
    content.redo_label = editor.redoLabel();
    content.zoom_text = std::format("{:.0f}%", view.zoom() * 100.0);
    content.zoom_fit = view.isFit();
    content.zoom_full = !view.isFit() && std::abs(view.zoom() - 1.0) < 1e-6;
    return content;
}
}
