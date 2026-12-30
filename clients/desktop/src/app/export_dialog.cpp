#include "app/export_dialog.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <format>
#include <utility>
#include <core/export.h>
#include <core/file_system.h>
#include <core/jpeg_pairs.h>
#include "logic/file_messages.h"
#include "logic/folder_tree.h"
#include "logic/messages.h"
#include "logic/photo_listing.h"
#include <system/file_browser.h>
#include <system/other_programs.h>

namespace fs = std::filesystem;

namespace desktop
{
namespace
{
constexpr int SIZES[] = {3840, 2560, 2048, 1600};
constexpr int SMALLEST_SIZE = 16;
constexpr int LARGEST_SIZE = 65535;

std::optional<int> sizeIn(std::string text)
{
    std::erase(text, ' ');
    int size = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), size);
    const bool is_valid = error == std::errc() && end == text.data() + text.size() && size >= SMALLEST_SIZE &&
        size <= LARGEST_SIZE;
    return is_valid ? std::optional(size) : std::nullopt;
}

std::vector<fs::path> writtenFiles(const core::Job & job)
{
    std::vector<fs::path> files;
    for (const core::JobItem & item : job.items)
        if (item.result && *item.result)
            files.push_back((*item.result)->file);
    return files;
}

struct SpaceTexts
{
    const char * name;
    const char * note;
};

SpaceTexts textsOf(color::OutputSpace space)
{
    switch (space)
    {
    case color::OutputSpace::DisplayP3: return {"export.display_p3", "export.display_p3_note"};
    case color::OutputSpace::AdobeRgb: return {"export.adobe_rgb", "export.adobe_rgb_note"};
    case color::OutputSpace::ProPhoto: return {"export.prophoto", "export.prophoto_note"};
    case color::OutputSpace::Srgb: break;
    }
    return {"export.srgb", "export.srgb_note"};
}

std::string pixels(const Texts & texts, int size)
{
    return texts("export.pixels", {{"number", std::to_string(size)}});
}
}

ExportDialog::ExportDialog(const Shared & shared) :
    m_shared(shared),
    m_workspace(shared.workspace),
    m_dialogs(shared.dialogs),
    m_progress(shared.progress),
    m_settings(shared.settings.now().exporting)
{
    if (const std::optional<fs::path> folder = system::exportFolder(); folder && !m_settings.folder)
    {
        m_settings.folder = folder;
        m_settings.beside_photos = false;
    }
}

void ExportDialog::addActions(Actions & actions)
{
    actions.add("export", {.run = [this] { ask(m_shared.chosenWithGroups()); },
        .is_enabled = [this] {
            if (m_hidden || hasNews())
                return true;
            const Gallery & gallery = m_shared.gallery;
            return m_shared.is_in_gallery() ? gallery.positionOf(gallery.current()) >= 0 : m_shared.editor.document() != nullptr;
        }});
    actions.add("show_export", {[this] { showEnded(); }});
    actions.add("dismiss_export", {[this] { dismissNotice(); }});
}

void ExportDialog::describe(WindowContent & content) const
{
    const Texts & texts = m_shared.texts;
    const core::Job * job = m_hidden ? m_workspace.jobs().find(*m_hidden) : nullptr;
    const std::string percent = job ? texts.count(size_t(job->progress() * 100.0f)) : std::string();
    content.export_label = job ? texts("topbar.exporting", {{"percent", percent}}) :
        texts(m_ended && !isComplete(*m_ended) ? "topbar.export_incomplete" : "topbar.export");
    content.export_tip = !job ? texts(hasNews() ? "topbar.exported_tip" : "topbar.export_tip") :
        texts("topbar.exporting_tip", {{"done", texts.count(job->finishedItems())}, {"count", texts.count(job->items.size())}}) +
            timeLeft(texts, *job, m_started) + " " + texts("topbar.importing_click");
    content.export_progress = job ? std::format("{:.0f}%", job->progress() * 100.0f) : std::string();
    content.has_export_news = hasNews();
    if (m_ended && m_notice.isShown())
    {
        content.export_text = isComplete(*m_ended) ? texts.counted("export.done_notice", m_ended->items.size()) :
            texts("export.ended_notice");
        content.export_show = texts(isComplete(*m_ended) && m_question.shares ? "export.share" : "import.show_details");
    }
}

bool ExportDialog::hasNews() const
{
    return m_ended && (!isComplete(*m_ended) || m_question.shares);
}

void ExportDialog::update()
{
    if (m_notice.update())
        dismissNotice();
}

void ExportDialog::dismissNotice()
{
    m_notice.hide();
    if (!hasNews())
        m_ended.reset();
    m_shared.redraw();
}

void ExportDialog::ask(std::vector<model::PhotoId> photos)
{
    if (m_hidden)
        return m_progress.showAgain(*std::exchange(m_hidden, std::nullopt));
    if (hasNews())
        return showEnded();
    if (!m_shared.finish_edits() || photos.empty() || m_is_running)
        return;
    dismissNotice();
    const size_t all = photos.size();
    photos = withoutJpegs(std::move(photos));
    if (photos.empty())
        return m_shared.tell(simple("export.only_jpegs"));
    const size_t left_out = all - photos.size();
    m_question = {.photos = std::move(photos), .left_out = left_out};
    if (m_settings.longest_side && !std::ranges::contains(SIZES, *m_settings.longest_side))
        m_question.other_size = std::to_string(*m_settings.longest_side);
    m_dialogs.show([this](const Texts & texts) { return describe(texts); });
    m_shared.redraw();
}

fs::path ExportDialog::target() const
{
    return m_settings.beside_photos || !m_settings.folder ? m_question.photos.front().path.parent_path() / core::EXPORT_SUBFOLDER :
        *m_settings.folder;
}

void ExportDialog::useFolder(const fs::path & folder)
{
    m_settings.folder = folder;
    m_settings.beside_photos = false;
    m_question.problem = nullptr;
    m_shared.redraw();
}

DialogContent ExportDialog::describe(const Texts & texts)
{
    const auto close = [this] { m_dialogs.close(); };
    const bool replaces = m_question.replaces;
    DialogField folder{.label = texts("export.folder"),
        .note = system::shownPath(target()),
        .choice = m_settings.beside_photos ? texts("export.beside_photos", {{"folder", std::string(core::EXPORT_SUBFOLDER)}}) :
            folderLabel(*m_settings.folder),
        .list = [this, &texts] { return folders(texts); }};
    DialogField size{.label = texts("export.size"),
        .note = m_question.other_size || m_settings.longest_side ? texts("export.size_note") : std::string(),
        .choice = m_question.other_size ? texts("export.other_size") :
            m_settings.longest_side ? pixels(texts, *m_settings.longest_side) : texts("export.full_size"),
        .list = [this, &texts] { return sizes(texts); }};
    if (m_question.other_size)
    {
        size.text = *m_question.other_size;
        size.ending = texts("export.pixels_unit");
        size.enter = [this](const std::string & text) {
            if (m_question.other_size)
                m_question.other_size = text;
            m_question.problem = nullptr;
        };
    }
    const bool is_tiff = m_settings.format == common::ExportFormat::Tiff;
    DialogField format{.label = texts("export.format"),
        .note = is_tiff ? texts("export.tiff_note") : std::string(),
        .choice = texts(is_tiff ? "export.tiff" : "export.jpeg"),
        .list = [this, &texts] { return formats(texts); }};
    const color::OutputSpace space = colours();
    DialogField colour_space{.label = texts("export.colours"),
        .note = texts(textsOf(space).note),
        .choice = texts(textsOf(space).name),
        .list = [this, &texts] { return spaces(texts); }};
    if (space != color::OutputSpace::Srgb)
    {
        colour_space.note += " " + texts("export.colours_look_note");
        if (system::SHARES_FILES)
            colour_space.note += " " + texts("export.colours_share_note");
    }
    DialogField quality{.label = texts("export.quality"), .number = m_settings.quality,
        .slide = [this](int value) { m_settings.quality = std::clamp(value, 1, 100); }};
    DialogField existing{.label = texts("export.existing"),
        .note = texts(replaces ? "export.replace_note" : "export.add_number_note",
            {{"name", core::toUtf8(m_question.photos.front().path.stem()) + (is_tiff ? " (2).tif" : " (2).jpg")}}),
        .choice = texts(replaces ? "export.replace" : "export.add_number"),
        .list = [this, &texts] { return waysToReplace(texts); }};
    std::vector<DialogField> fields{std::move(folder), std::move(size), std::move(format), std::move(colour_space)};
    if (!is_tiff)
        fields.push_back(std::move(quality));
    fields.push_back(std::move(existing));
    std::vector<std::string> lines{namesOf(m_question.photos)};
    if (m_question.left_out > 0)
        lines.push_back(texts.counted("export.jpegs_left_out", m_question.left_out));
    std::vector<DialogButton> buttons{{.label = texts("button.export"), .action = [this] { answer(); }, .is_default = true,
        .is_enabled = !m_question.is_answered}};
    if (system::SHARES_FILES)
        buttons.push_back({.label = texts("export.share"), .action = [this] { answer(true); }, .is_enabled = !m_question.is_answered});
    buttons.push_back({.label = texts("button.cancel"), .action = close});
    return DialogContent{.title = texts.counted("export.title", m_question.photos.size()),
        .lines = std::move(lines),
        .fields = std::move(fields),
        .problem = m_question.problem ? m_question.problem(texts) : std::string(),
        .buttons = std::move(buttons),
        .cancel = close};
}

std::vector<MenuItem> ExportDialog::folders(const Texts & texts)
{
    std::vector<MenuItem> items{{.label = texts("export.beside_photos", {{"folder", std::string(core::EXPORT_SUBFOLDER)}}),
        .action = [this] {
            m_settings.beside_photos = true;
            m_question.problem = nullptr;
        },
        .is_chosen = m_settings.beside_photos}};
    const std::optional<fs::path> usual = system::exportFolder();
    if (usual && m_settings.folder != usual)
        items.push_back({.label = system::shownPath(*usual), .action = [this, usual] { useFolder(*usual); }});
    if (m_settings.folder)
        items.push_back({.label = system::shownPath(*m_settings.folder), .action = [this] { useFolder(*m_settings.folder); },
            .is_chosen = !m_settings.beside_photos});
    items.push_back({.label = texts("export.choose_folder"),
        .action = [this] {
            const fs::path start = m_settings.beside_photos ? m_question.photos.front().path.parent_path() : target();
            m_shared.choose_folder(start, [this, alive = std::weak_ptr(m_alive), number = m_dialogs.number()](
                const fs::path & folder) {
                if (alive.lock() && m_dialogs.number() == number)
                    useFolder(folder);
            });
        },
        .starts_group = true});
    return items;
}

std::vector<MenuItem> ExportDialog::sizes(const Texts & texts)
{
    const auto choose = [this](std::optional<int> size) {
        return [this, size] {
            m_question.other_size.reset();
            m_question.problem = nullptr;
            m_settings.longest_side = size;
        };
    };
    std::vector<MenuItem> items{{.label = texts("export.full_size"), .action = choose({}),
        .is_chosen = !m_question.other_size && !m_settings.longest_side}};
    for (const int size : SIZES)
        items.push_back({.label = pixels(texts, size), .action = choose(size),
            .is_chosen = !m_question.other_size && m_settings.longest_side == size});
    items.push_back({.label = texts("export.other_size"),
        .action = [this] {
            if (!m_question.other_size)
                m_question.other_size = m_settings.longest_side ? std::to_string(*m_settings.longest_side) : std::string();
        },
        .is_chosen = m_question.other_size.has_value()});
    return items;
}

std::vector<MenuItem> ExportDialog::formats(const Texts & texts)
{
    const auto item = [&](const char * label, common::ExportFormat format) {
        return MenuItem{.label = texts(label), .action = [this, format] { m_settings.format = format; },
            .is_chosen = m_settings.format == format};
    };
    return {item("export.jpeg", common::ExportFormat::Jpeg), item("export.tiff", common::ExportFormat::Tiff)};
}

color::OutputSpace ExportDialog::colours() const
{
    const bool fits = m_settings.colours != color::OutputSpace::ProPhoto || m_settings.format == common::ExportFormat::Tiff;
    return fits ? m_settings.colours : color::OutputSpace::Srgb;
}

std::vector<MenuItem> ExportDialog::spaces(const Texts & texts)
{
    std::vector<MenuItem> items;
    for (const auto & [space, name] : color::OUTPUT_SPACE_NAMES)
        if (space != color::OutputSpace::ProPhoto || m_settings.format == common::ExportFormat::Tiff)
            items.push_back({.label = texts(textsOf(space).name), .action = [this, space] { m_settings.colours = space; },
                .is_chosen = colours() == space});
    return items;
}

std::vector<MenuItem> ExportDialog::waysToReplace(const Texts & texts)
{
    return {{.label = texts("export.add_number"), .action = [this] { m_question.replaces = false; },
                .is_chosen = !m_question.replaces},
        {.label = texts("export.replace"), .action = [this] { m_question.replaces = true; },
            .is_chosen = m_question.replaces}};
}

void ExportDialog::refuse(Message problem)
{
    m_question.is_answered = false;
    m_question.problem = std::move(problem);
    m_shared.redraw();
}

void ExportDialog::answer(bool shares)
{
    if (m_question.is_answered)
        return;
    if (m_question.other_size)
    {
        const std::optional<int> size = sizeIn(*m_question.other_size);
        if (!size)
            return refuse([](const Texts & texts) {
                return texts("export.wrong_size", {{"smallest", std::to_string(SMALLEST_SIZE)},
                    {"largest", std::to_string(LARGEST_SIZE)}});
            });
        m_settings.longest_side = size;
    }
    m_question.is_answered = true;
    m_question.shares = shares;
    m_question.problem = nullptr;
    const auto answered = m_workspace.onMainThread<model::Result<fs::path>>([this, alive = std::weak_ptr(m_alive),
        number = m_dialogs.number()](const model::Result<fs::path> & folder) {
        if (!alive.lock() || m_dialogs.number() != number)
            return;
        if (folder)
            start(*folder);
        else
            refuse(whyNotThisFolder(folder.error()));
    });
    m_workspace.services().workers->run(core::WorkKind::Load, [disk = m_workspace.services().disk, folder = target(),
        makes_folder = m_settings.beside_photos || m_settings.folder == system::exportFolder(), answered] {
        const model::Result<void> made = makes_folder ? disk->createFolders(folder) : model::Result<void>();
        answered(made ? disk->realPath(folder) : std::unexpected(made.error()));
    });
    m_shared.redraw();
}

void ExportDialog::start(const fs::path & folder)
{
    m_shared.settings.change([exporting = m_settings](common::Settings & settings) { settings.exporting = exporting; });
    m_folder = target();
    const core::ImageOptions image = m_settings.format == common::ExportFormat::Tiff ?
        core::ImageOptions(model::TiffOptions{}) : model::JpegOptions{.quality = m_settings.quality};
    const auto started = core::startExport(m_workspace, m_question.photos, {.folder = folder,
        .longest_side = m_settings.longest_side,
        .image = image,
        .colours = m_question.shares ? color::OutputSpace::Srgb : colours(),
        .replace = m_question.replaces});
    if (!started)
        return refuse(whyNotThisFolder(started.error()));
    m_is_running = true;
    m_started = std::chrono::steady_clock::now();
    m_progress.follow(*started, [this](const core::Job & job) { finish(job); }, {.on_hide = [this, number = *started] { m_hidden = number; }});
}

void ExportDialog::finish(const core::Job & job)
{
    m_is_running = false;
    const std::vector<fs::path> files = writtenFiles(job);
    system::announcePictures(files);
    if (!m_hidden)
        return showResult(job);
    // The user may be in the middle of something else.
    m_hidden.reset();
    m_ended = job;
    m_notice.show();
    m_shared.redraw();
}

void ExportDialog::showEnded()
{
    if (!m_ended || !m_shared.finish_edits())
        return;
    const core::Job job = *std::exchange(m_ended, std::nullopt);
    m_notice.hide();
    showResult(job);
    m_shared.redraw();
}

void ExportDialog::showResult(const core::Job & job)
{
    const std::vector<fs::path> files = writtenFiles(job);
    const Message result = describeResult(job, system::shownPath(m_folder));
    if (!result)
        return m_dialogs.close();
    const auto close = [this] { m_dialogs.close(); };
    m_dialogs.show([this, result, files, close, stopped = job.cancelled](const Texts & texts) {
        DialogContent content{.title = texts(files.empty() ? "export.failed" : stopped ? "export.stopped" : "export.done"),
            .lines = {result(texts)},
            .cancel = close};
        if (!files.empty() && system::hasFileBrowser())
            content.buttons.push_back({.label = texts("menu.show_in_explorer"), .action = [this, file = files.front()] {
                m_dialogs.close();
                m_shared.showInExplorer(file, false);
            }});
        if (!files.empty() && system::SHARES_FILES)
            content.buttons.push_back({.label = texts("export.share"), .action = [this, files] { share(files); }});
        content.buttons.push_back({.label = texts("button.close"), .action = close, .is_default = true});
        return content;
    });
    if (m_question.shares && files.size() == job.items.size())
        share(files);
}

void ExportDialog::share(const std::vector<fs::path> & files)
{
    if (system::share(files))
        return;
    m_dialogs.close();
    m_shared.tell(simple("export.not_shared"));
}
}
