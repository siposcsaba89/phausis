#include "app/application.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <common/start_log.h>
#include <core/file_system.h>
#include <log/log.h>
#include <log/log_files.h>
#include <model/program_name.h>
#include <core/file_saver.h>
#include <rawio/jpeg_files.h>
#include <render/image_version.h>
#include <render/lens_measurement.h>
#include <app/backup_tasks.h>
#include "app/graphics_tasks.h"
#include <app/editor_menu.h>
#include "app/help_tasks.h"
#include "app/key_press.h"
#include "app/language_tasks.h"
#include "app/look_tasks.h"
#include <app/memory_tasks.h>
#include <app/touch_gallery.h>
#include <app/touch_tasks.h>
#include <app/work_tasks.h>
#include "app/resources.h"
#include "app/settings_window.h"
#include "app/screen_notes.h"
#include "logic/history_list.h"
#include "logic/key_texts.h"
#include <logic/layout.h>
#include "logic/log_error.h"
#include "logic/messages.h"
#include "logic/photo_formats.h"
#include "system/folders.h"
#include <system/bars.h>
#include <system/work_notice.h>
#include "system/system.h"

namespace desktop
{
namespace
{
constexpr model::Size WANTED_SIZE{1600, 900};
/// A picture that is ready within this share of the time between two images of the screen appears in the same frame as the control
/// that changed it.
constexpr double HOLD_SHARE = 0.72;
constexpr float USUAL_REFRESH_RATE = 60.0f;
constexpr double LONGEST_WAIT = 500.0; /// milliseconds
constexpr double WAIT_STEP = 5.0;
constexpr double SLOW = 500.0; /// milliseconds in which the window does not answer
constexpr float WHEEL_ZOOM = 1.25f;
constexpr float PICK_RADIUS = 5.0f; /// dp
constexpr float CLICK_DISTANCE = 4.0f; /// dp; a longer way moves the photo
constexpr float SMALLEST_ZOOM_FRAME = 8.0f; /// dp
constexpr float SWIPE_DISTANCE = 60.0f; /// dp
constexpr double NEVER = std::numeric_limits<double>::infinity();

double now()
{
    return double(SDL_GetTicksNS()) * 1e-6;
}

double holdTime(SDL_Window * window)
{
    const SDL_DisplayMode * mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
    return HOLD_SHARE * 1000.0 / std::max(mode ? mode->refresh_rate : 0.0f, USUAL_REFRESH_RATE);
}

/// Writes into the log what made the window wait.
class SlowNote
{
public:
    explicit SlowNote(const char * what) : m_what(what) {}
    ~SlowNote()
    {
        if (const double time = now() - m_start; time > SLOW)
            logging::warning("{} took {:.0f} ms", m_what, time);
    }
private:
    const char * m_what;
    double m_start = now();
};

std::optional<model::ParamId> idOf(const std::string & param)
{
    const core::ParamInfo * info = core::findParam(param);
    return info ? std::optional(info->id) : std::nullopt;
}
}

model::Result<std::unique_ptr<Application>> Application::create(StartOptions options, CreateRenderer create_renderer)
{
    std::unique_ptr<Application> application(new Application(std::move(options), std::move(create_renderer)));
    if (const auto started = application->start(); !started)
        return std::unexpected(started.error());
    return application;
}

Application::Application(StartOptions options, CreateRenderer create_renderer) :
    m_options(std::move(options)), m_create_renderer(std::move(create_renderer))
{
}

Application::~Application()
{
    SDL_RemoveEventWatch(watchSystem, this);
    if (m_ui)
        m_ui->leaveTextField();
    // The renderer can wait for an image of the window, and both need the device.
    if (m_graphics && m_graphics->display())
        m_graphics->display()->stop();
    while (!m_parts.empty())
        m_parts.pop_back();
    m_idle_thumbnails.reset();
    m_steps.reset();
    m_progress.reset();
    m_dialogs.reset();
    m_next_photo.reset();
    m_resting_photo.reset();
    m_flow.reset();
    m_explorer.reset();
    m_photo_data.reset();
    m_gallery.reset();
    m_curve.reset();
    m_crop.reset();
    m_gradients.reset();
    m_spots.reset();
    m_editor.reset();
    m_program.reset();
    m_renderer.reset();
}

const Layout & Application::layout() const
{
    return layoutFor(m_layouts ? m_layouts->choice() : m_options.layout, {.is_touch = m_options.is_touch_device});
}

void Application::useLayout()
{
    logging::fact("Layout of the window: " + std::string(layout().name));
    m_dialogs->useLargeTargets(layout().for_touch);
    if (m_explorer)
        m_explorer->useTouch(layout().for_touch);
    if (std::exchange(m_used_layout, &layout()) != &layout())
        m_show_opened = m_was_large = false;
    refreshSize();
}

bool Application::createWindow()
{
    if (!m_options.focus)
        SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
    const SDL_DisplayID display = SDL_GetPrimaryDisplay();
    const float scale = m_options.scale > 0.0f ? m_options.scale : std::max(1.0f, SDL_GetDisplayContentScale(display));
    const model::Size smallest{int(layout().smallest.width * scale), int(layout().smallest.height * scale)};
    if (remembersPlace())
        m_place = WindowPlace(m_settings->now().window, smallest);
    const common::WindowPlace & place = m_place.normal();
    model::Size size = m_options.window;
    if (place.width > 0)
        size = {place.width, place.height};
    if (size.width <= 0 || size.height <= 0)
    {
        SDL_Rect usable{0, 0, WANTED_SIZE.width, WANTED_SIZE.height};
        SDL_GetDisplayUsableBounds(display, &usable);
        size = {std::min(int(WANTED_SIZE.width * scale), usable.w * 95 / 100),
                std::min(int(WANTED_SIZE.height * scale), usable.h * 90 / 100)};
    }
    const SDL_PropertiesID properties = SDL_CreateProperties();
    SDL_SetStringProperty(properties, SDL_PROP_WINDOW_CREATE_TITLE_STRING, model::PROGRAM_NAME);
    SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, size.width);
    SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, size.height);
    SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_X_NUMBER, place.has_position ? place.x : SDL_WINDOWPOS_UNDEFINED);
    SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_Y_NUMBER, place.has_position ? place.y : SDL_WINDOWPOS_UNDEFINED);
    SDL_SetNumberProperty(properties, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
    m_window.reset(SDL_CreateWindowWithProperties(properties));
    SDL_DestroyProperties(properties);
    if (!m_window)
        return false;
    SDL_SetWindowMinimumSize(m_window.get(), std::min(size.width, smallest.width), std::min(size.height, smallest.height));
    m_place.begin(*m_window);
    if (remembersPlace() && m_settings->now().window.is_maximised)
        SDL_MaximizeWindow(m_window.get());
    system::useDarkFrame(m_window.get());
    system::onEndOfSession(m_window.get(), logging::finish);
    return true;
}

model::Result<void> Application::start()
{
    auto texts = Texts::load(programFolder() / "ui" / "texts");
    if (!texts)
        return std::unexpected(texts.error());
    m_texts = std::move(*texts);
    m_settings = std::make_unique<common::SettingsStore>(m_options.settings_file.value_or(common::defaultSettingsFile()));
    if (m_options.language.empty())
        m_options.language = m_settings->now().language;
    if (m_options.layout.empty())
        m_options.layout = isLayoutChoice(m_settings->now().layout) ? m_settings->now().layout : AUTOMATIC_LAYOUT;
    m_texts.choose(bestLanguage(m_texts, m_options.language));
    m_keys = KeyTable(m_settings->now().keys);
    nameKeys();
    logging::fact("Language of the window: " + m_texts.language());

    auto lock = common::DataLock::take();
    if (!lock)
        return std::unexpected(model::Error{lock.error().code, lock.error().message +
            (lock.error().code == model::ErrorCode::AccessDenied ? ". An AI program that has used it keeps it for two "
            "minutes after its last request" : "")});
    if (!createWindow())
        return std::unexpected(model::Error{model::ErrorCode::IoFailure, SDL_GetError()});
    if (m_options.graphics.chip.empty())
        m_options.graphics.chip = m_settings->now().graphics_chip.id;
    m_options.graphics.saves_energy = !system::hasSparePower();
    auto graphics = gpu::Graphics::create(m_window.get(), m_options.graphics);
    if (!graphics && (!m_options.graphics.chip.empty() || m_options.graphics.saves_energy))
    {
        logError("The chosen graphics chip cannot be used", graphics.error());
        m_options.graphics.chip.clear();
        m_options.graphics.saves_energy = false;
        graphics = gpu::Graphics::create(m_window.get(), m_options.graphics);
    }
    if (!graphics)
        return std::unexpected(graphics.error());
    m_graphics = std::move(*graphics);
    noteScreens(m_window.get());
    auto ui = Ui::create(m_window.get(), m_graphics->renderer(), m_graphics->picture(gpu::PictureSide::Edited),
        m_graphics->picture(gpu::PictureSide::Before), m_graphics->picture(gpu::PictureSide::Map), m_graphics->thumbnails(),
        m_texts, layout(), *this);
    if (!ui)
        return std::unexpected(ui.error());
    m_ui = std::move(*ui);
    connectTouch();
    m_dialogs = Dialogs::create(m_ui->context(), *m_graphics, m_texts);
    if (!m_dialogs)
        return std::unexpected(model::Error{model::ErrorCode::IoFailure, "the folder \"ui\" is missing or damaged"});
    useLayout();
    m_read_ahead = std::make_shared<ReadAhead>(common::openPhotoFiles(m_options.files), m_options.files,
        render::measureLens);
    m_renderer = m_create_renderer(*m_graphics, m_read_ahead);
    startCore(std::move(*lock));
    startPictures();

    if (!m_options.native_title_bar)
        m_own_title_bar = m_title_bar.install(m_window.get(),
            [this](int x, int y) { return m_ui->titleBarArea(x, y); },
            [this, wake = m_wake_up.signal()] {
                m_reasons.add(DrawReason::WindowState);
                wake();
            });
    if (m_options.path)
    {
        m_in_gallery = m_options.files->isFolder(*m_options.path);
        open(*m_options.path);
    }
    else
        openLastFolder();
    refreshSize();
    SDL_AddEventWatch(watchSystem, this);
    m_reasons.add(DrawReason::Start);
    if (m_options.offers_report && !logging::takeUnexpectedEnds(common::logFolder()).empty())
        m_report->offerAfterCrash();
    drawNow();
    if (!m_options.hidden)
        SDL_ShowWindow(m_window.get());
    return {};
}

void Application::startPictures()
{
    m_flow = std::make_unique<PictureFlow>(PictureFlow::Parts{m_renderer, m_workspace->services().source, *m_graphics, *m_ui,
        *m_editor, m_view, *m_crop, *m_spots, *m_gradients, *m_curve, m_counts, m_map},
        PictureFlow::Callbacks{.on_ready = m_wake_up.signal(),
            .on_change = [this](DrawReason reason) { m_reasons.add(reason); },
            .on_shown = [this] { m_ui->show(content()); },
            .fail = [this](const model::Error & error) { fail(error); },
            .scale = [this] { return windowScale(); }});
    m_flow->addActions(m_actions);
    m_resting_photo = std::make_unique<RestingPhoto>(m_renderer);
    m_next_photo = std::make_unique<NextPhoto>(m_read_ahead, *m_workspace, *m_files, *m_gallery);
    addPart<MemoryTasks>(MemoryTasks::Callbacks{.drop_prepared = [this] {
            m_next_photo->drop();
            m_large->dropPrepared();
        },
        .drop_pictures = [this] { m_side_by_side->dropNext(); },
        .load_again = [this] {
            if (!m_in_gallery)
                m_flow->loadBehindPicture();
        },
        .wake_up = m_wake_up.signal()});
}

void Application::startCore(common::DataLock lock)
{
    m_program = std::make_unique<common::Program>(std::move(lock), m_options.files, m_renderer, m_wake_up.signal(),
        std::make_shared<core::GalleryHistory>(), m_options.places ? m_options.places : core::systemImportPlaces(),
        m_options.catalogue);
    m_workspace = &m_program->workspace();

    m_editor = std::make_unique<Editor>(*m_workspace, m_workspace->services().workers,
        [this] { m_reasons.add(DrawReason::Edit); });
    m_explorer = std::make_unique<Explorer>(*m_workspace, *m_settings, m_texts,
        Explorer::Callbacks{.on_change = [this] { m_reasons.add(DrawReason::Gallery); },
            .on_folders = [this] {
                if (m_in_gallery && !isGalleryCovered() && m_explorer->isShown())
                    m_reasons.add(DrawReason::Gallery);
            },
            .show = [this](const std::filesystem::path & folder) { showFolder(folder); },
            .tell = [this](Message message) { m_editor->showNotice(std::move(message)); }});
    m_curve = std::make_unique<CurveTool>(*m_editor);
    m_picker = std::make_unique<PickerTool>([this](model::Point point) { pickWhiteBalance(point); });
    m_crop = std::make_unique<CropTool>(*m_editor);
    m_spots = std::make_unique<SpotTool>(*m_editor);
    m_gradients = std::make_unique<GradientTool>(*m_editor);
    m_photo_tools = {&m_no_tool, m_picker.get(), m_crop.get(), m_spots.get(), m_gradients.get(), &m_map};
    const auto jpegs = std::make_shared<rawio::JpegFiles>(core::saver(m_options.files));
    m_gallery = std::make_unique<Gallery>(*m_workspace, ThumbnailServices{
        .source = m_workspace->services().source,
        .renderer = m_renderer,
        .writer = jpegs,
        .decode = [jpegs](std::span<const std::byte> jpeg) { return jpegs->decodeJpeg(jpeg); },
        .image_version = render::IMAGE_VERSION,
        .cache = catalog::openPhotoCache(m_options.thumbnail_cache.value_or(catalog::defaultPhotoCacheFile()),
            {.report = [](const std::string & problem) { logging::warning("{}", problem); }}),
        .catalogue = m_workspace->services().catalogue},
        Gallery::Callbacks{
            .on_change = [this] { m_reasons.add(DrawReason::Gallery); },
            .on_problem = [this](Message problem) { m_editor->showNotice(std::move(problem)); },
            .on_ready = m_wake_up.signal(),
            .watch = m_explorer->watch(),
            .folders = [files = m_options.files](const std::filesystem::path & folder) { return system::folderNames(*files, folder); }});
    m_photo_data = std::make_unique<PhotoData>(*m_workspace, [this] { m_reasons.add(DrawReason::Gallery); });
    m_explorer->attach(*m_gallery, m_ui->gallery(), m_ui->document());
    m_explorer->useTouch(layout().for_touch);
    m_progress = std::make_unique<JobProgress>(*m_workspace, *m_dialogs, [this] { m_reasons.add(DrawReason::Gallery); });
    m_steps = std::make_unique<ChangeSteps>(*m_workspace, *m_progress,
        ChangeSteps::Callbacks{.on_change = [this] { m_reasons.add(DrawReason::Gallery); },
            .tell = [this](Message message) { m_editor->showNotice(std::move(message)); },
            .on_step = [this](const core::Job & job) { m_large->showChanged(job); }});
    m_idle_thumbnails = std::make_unique<IdleThumbnails>(*m_gallery);
    m_shared.reset(new Shared{.workspace = *m_workspace,
        .settings = *m_settings,
        .texts = m_texts,
        .actions = m_actions,
        .keys = m_keys,
        .ui = *m_ui,
        .dialogs = *m_dialogs,
        .progress = *m_progress,
        .steps = *m_steps,
        .editor = *m_editor,
        .gallery = *m_gallery,
        .explorer = *m_explorer,
        .redraw = [this] { m_reasons.add(DrawReason::Gallery); },
        .tell = [this](Message message) { m_editor->showNotice(std::move(message)); },
        .is_in_gallery = [this] { return m_in_gallery; },
        .is_large = [this] { return isGalleryCovered(); },
        .is_for_touch = [this] { return layout().for_touch; },
        .on_mark = [this](const core::MarkPatch & patch) { m_large->marked(patch); },
        .finish_edits = [this] { return finishEdits(); },
        .choose_folder = [this](const auto & start, auto chosen) {
            chooseFolder(m_window.get(), start, m_dialog_open, answerLater(std::move(chosen)));
        },
        .choose_source = [this](const auto & start, auto chosen) {
            chooseSource(m_window.get(), start, m_dialog_open, answerLater(std::move(chosen)));
        },
        .choose_file = [this](std::string types, std::string endings, auto chosen) {
            chooseFile(m_window.get(), {}, m_dialog_open, {std::move(types), std::move(endings), m_texts("dialog.all_files")},
                answerLater(std::move(chosen)));
        },
        .reload_window = [this] {
            m_window_is_outdated = true;
            m_reasons.add(DrawReason::Key);
        }});
    startParts();
    addActions();
    m_settings->subscribe([this] { takeKeys(); });
    if (!m_program->profileProblems().empty())
        m_editor->showNotice(simple("notice.profiles_unreadable"));
    if (!m_settings->wasRead())
        m_editor->showNotice([file = core::toUtf8(m_settings->file())](const Texts & texts) {
            return texts("notice.settings_unreadable", {{"file", file}});
        });
}

void Application::startParts()
{
    addPart<LanguageTasks>(m_texts, m_options.language);
    std::vector<LayoutTasks::Choice> layouts{{std::string(AUTOMATIC_LAYOUT), "layout.automatic"}};
    for (const Layout & layout : LAYOUTS)
        layouts.push_back({std::string(layout.name), layout.text});
    m_layouts = &addPart<LayoutTasks>(std::move(layouts), m_options.layout);
    addPart<TouchTasks>([this] { return m_options.is_touch_device || layout().name == "touch"; });
    addPart<ScreenColourTasks>(m_window.get(), *m_graphics, m_options.screen_choice, m_options.read_screen);
    addPart<GraphicsTasks>(*m_graphics);
    m_panel = &addPart<PanelTasks>(*m_curve, m_counts, m_map);
    addPart<HelpTasks>();
    addPart<EditorMenu>();
    addPart<SettingsWindow>(m_parts);
    auto & settings = addPart<SettingsTasks>();
    auto & presets = addPart<PresetTasks>(settings);
    m_marks = &addPart<MarkTasks>();
    auto & sharpness = addPart<SharpnessTasks>();
    m_groups = &addPart<GroupTasks>(sharpness);
    m_filters = &addPart<FilterTasks>(sharpness);
    m_export = &addPart<ExportDialog>();
    auto & renaming = addPart<RenameDialog>();
    m_files = &addPart<FileTasks>(FileTasks::Others{*m_export, renaming, settings, presets, *m_marks, *m_groups},
        FileTasks::Callbacks{.open_photo = [this](int photo) { openPhoto(photo); },
            .show_gallery = [this] { showGallery(); },
            .show_folder = [this](const std::filesystem::path & folder) { openFolder(folder); },
            .leave_crop = [this] { leaveCrop(); }});
    m_import = &addPart<ImportDialog>([this](const core::Job & job, const std::filesystem::path & root) {
        showImported(job, root);
    });
    m_report = &addPart<ReportTasks>(m_options.report_folder);
    addPart<LookTasks>(*m_graphics);
    addPart<UpdateTasks>(m_options.updates);
    addPart<BackupTasks>();
    if constexpr (system::ANNOUNCES_WORK)
        addPart<WorkTasks>(m_wake_up.signal());
    m_large = &addPart<LargeView>(*m_graphics, m_map, m_wake_up.signal());
    m_side_by_side = &addPart<SideBySideView>(*m_graphics, *m_large, *m_marks, m_map, m_wake_up.signal());
    m_touch_gallery = &addPart<TouchGallery>(TouchGallery::Others{*m_large, *m_groups, *m_files, settings, presets});
}

void Application::run()
{
    while (step(std::chrono::duration<double, std::milli>(NEVER)))
    {
    }
    while (!close())
    {
    }
}

void Application::takeKeys()
{
    KeyTable keys(m_settings->now().keys);
    if (keys == m_keys)
        return;
    m_keys = std::move(keys);
    m_shared->reload_window();
}

void Application::nameKeys()
{
    if (layout().for_touch)
        putMenuNames(m_texts);
    else
        putKeys(m_texts, m_keys);
}

void Application::reloadWindow()
{
    m_window_is_outdated = false;
    nameKeys();
    m_label.dismiss();
    const bool is_loaded = m_ui->reload(layout());
    m_layouts->loaded(is_loaded);
    if (!is_loaded)
        return;
    useLayout();
    m_explorer->moveTo(m_ui->document());
    m_large->forgetElements();
    m_side_by_side->forgetElements();
    m_dialogs->pullToFront();
    m_flow->showAgain();
}

bool Application::remembersPlace() const
{
    return !m_options.hidden && m_options.window.width <= 0 && !m_options.only_input_from;
}

void Application::endByUser()
{
    const bool is_importing = m_workspace->jobs().isRunning(core::JobKind::Import), is_exporting = m_workspace->jobs().isRunning(core::JobKind::Export);
    if (!m_options.only_input_from && (is_importing || is_exporting))
    {
        const std::string text = m_texts(is_importing && is_exporting ? "close.both_running" : is_importing ? "close.import_running" : "close.export_running"),
            stop = m_texts("close.stop_import"), stay = m_texts(is_importing && is_exporting ? "close.keep_working" : is_importing ? "close.keep_importing" : "close.keep_exporting");
        const SDL_MessageBoxButtonData buttons[] = {{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, stay.c_str()},
                                                    {0, 1, stop.c_str()}};
        const SDL_MessageBoxData box{.flags = SDL_MESSAGEBOX_WARNING, .window = m_window.get(), .title = model::PROGRAM_NAME,
            .message = text.c_str(), .numbuttons = 2, .buttons = buttons};
        int answer = 0;
        if (SDL_ShowMessageBox(&box, &answer) && answer != 1)
            return;
    }
    m_running = false;
}

bool Application::close()
{
    if (remembersPlace() && !(SDL_GetWindowFlags(m_window.get()) & SDL_WINDOW_HIDDEN))
        m_settings->change([place = m_place.of(*m_window)](common::Settings & settings) { settings.window = place; });
    SDL_HideWindow(m_window.get());
    leaveCrop();
    m_editor->cancelChange();
    m_ui->leaveTextField();
    m_explorer->save();
    m_panel->save();
    m_workspace->close();
    m_workspace->waitUntilClosed();
    const std::vector<model::PhotoId> unsaved = m_workspace->unsavedPhotos();
    if (unsaved.empty())
        return true;
    for (const model::PhotoId & photo : unsaved)
        logging::error("The edit of {} is not saved", logging::quoted(photo.path));

    const std::string text = unsaved.size() == 1 ?
        m_texts("close.unsaved_photo", {{"name", fileName(unsaved.front())}}) :
        m_texts.counted("close.unsaved_photos", unsaved.size());
    const std::string try_again = m_texts("close.try_again");
    const std::string without_saving = m_texts("close.without_saving");
    const SDL_MessageBoxButtonData buttons[] = {{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 0, try_again.c_str()},
                                                {0, 1, without_saving.c_str()}};
    const SDL_MessageBoxData box{.flags = SDL_MESSAGEBOX_WARNING,
        .title = model::PROGRAM_NAME,
        .message = text.c_str(),
        .numbuttons = 2,
        .buttons = buttons};
    int answer = 0;
    return !SDL_ShowMessageBox(&box, &answer) || answer == 1;
}

void Application::fail(const model::Error & error)
{
    logging::error("The window cannot draw any more: {}", error.message);
    m_running = false;
    if (!m_options.only_input_from)
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, model::PROGRAM_NAME,
            m_texts("notice.graphics_lost").c_str(), m_window.get());
}

bool Application::isPaused() const
{
    return !m_image_size && SDL_GetWindowFlags(m_window.get()) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED);
}

bool Application::isLarge() const
{
    return m_large && m_large->isOpen();
}

bool Application::isSideBySide() const
{
    return m_side_by_side && m_side_by_side->isOpen();
}

View & Application::shownView()
{
    return isSideBySide() ? m_side_by_side->view() : isLarge() ? m_large->view() : m_view;
}

const View & Application::shownView() const
{
    return isSideBySide() ? m_side_by_side->view() : isLarge() ? m_large->view() : m_view;
}

bool Application::isMoving() const
{
    return m_editor->isChanging() || shownView().isMoving() || isPanning();
}

bool Application::isPanning() const
{
    return m_panning || m_map.isDragging();
}

bool Application::isSettled() const
{
    if (!m_editor->opening().empty() || m_paths_done != m_path_number || isMoving() || m_reasons.any() || m_prepared ||
        m_flow->isWaiting() || !m_gallery->isIdle() || !m_steps->isIdle())
        return false;
    if (isGalleryCovered())
        return m_photo_data->isIdle() && (isLarge() ? m_large->isIdle() : m_side_by_side->isIdle()) && m_ui->context().GetNextUpdateDelay() > 0.1;
    if (m_in_gallery)
        return m_photo_data->isIdle() && m_ui->gallery().missing(*m_gallery) == 0 && m_ui->context().GetNextUpdateDelay() > 0.1;
    return m_flow->showsLastRequest() && m_ui->context().GetNextUpdateDelay() > 0.1;
}

bool Application::step(std::chrono::duration<double, std::milli> longest_wait)
{
    const bool paused = isPaused();
    if (m_in_gallery)
        m_next_photo->drop();
    else if (!paused && isSettled())
        m_next_photo->prepare();
    double wait = longest_wait.count();
    double ui_due = NEVER;
    if (!paused)
    {
        if (m_prepared)
            wait = std::min(wait, m_hold_until - now());
        else if (m_reasons.any() || shownView().isAnimated() || m_touch->isRunningOn() || m_ui->gallery().isFrameScrolling())
            wait = 0.0;
        else
        {
            ui_due = now() + m_ui->context().GetNextUpdateDelay() * 1000.0;
            wait = std::min(wait, ui_due - now());
        }
        wait = std::min(wait, m_label.due() - now());
        if (const std::optional<double> due = m_touch->holdDue())
            wait = std::min(wait, *due - now());
        if (m_waiting_since)
            wait = std::max(wait, WAIT_STEP);
    }
    std::vector<std::optional<core::Time>> deadlines{m_workspace->nextDeadline(), m_gallery->nextDeadline(),
             m_explorer->nextDeadline(), m_photo_data->nextDeadline(), m_progress->nextDeadline(),
             m_idle_thumbnails->nextDeadline(), m_resting_photo->nextDeadline()};
    for (const PhotoTool * tool : m_photo_tools)
        deadlines.push_back(tool->nextDeadline());
    for (const auto & part : m_parts)
        deadlines.push_back(part->nextDeadline());
    for (const std::optional<core::Time> & deadline : deadlines)
        if (deadline)
            wait = std::min(wait, std::chrono::duration<double, std::milli>(*deadline -
                std::chrono::steady_clock::now()).count());

    SDL_Event event;
    const bool has_event = wait <= 0.0 ? SDL_PollEvent(&event) :
        SDL_WaitEventTimeout(&event, wait > 1e9 ? -1 : int(std::ceil(wait)));
    if (has_event)
    {
        do
            handle(event);
        while (SDL_PollEvent(&event));
    }
    m_touch->holdIfDue();
    const SlowNote note("Bringing the window up to date");
    m_workspace->runPending();
    m_gallery->update();
    m_explorer->update();
    m_progress->update();
    for (const auto & part : m_parts)
        part->update();
    for (PhotoTool * tool : m_photo_tools)
        tool->update();
    updatePhotoData();
    m_idle_thumbnails->update(m_in_gallery && !isPaused() && !m_dialogs->isOpen() && m_workspace->jobs().isIdle());
    if (m_resting_photo->update(m_in_gallery && !isGalleryCovered() &&
        (m_editor->document() || m_large->hasRendered() || m_side_by_side->hasRendered())))
    {
        m_flow->loadAgain();
        m_large->forgetRendered();
        m_side_by_side->forgetRendered();
    }
    if (paused || !m_running)
        return m_running;
    if (m_in_gallery && !isGalleryCovered() && m_gallery->hasThumbnails())
        m_reasons.add(DrawReason::Thumbnails);

    if (!m_in_gallery && m_editor->saveState() != m_shown_save_state)
        m_reasons.add(DrawReason::Edit);
    if (now() >= ui_due - 1.0)
        m_reasons.add(DrawReason::UiTimer);
    if (m_label.takeDue(now()))
    {
        m_ui->showLabel();
        m_reasons.add(DrawReason::UiTimer);
    }
    if (shownView().isAnimated())
        m_reasons.add(DrawReason::Zoom);
    if (!m_prepared && m_touch->isRunningOn())
    {
        m_touch->runOn();
        m_reasons.add(DrawReason::Pointer);
    }
    if (!m_prepared && m_ui->gallery().isFrameScrolling())
        m_reasons.add(DrawReason::Pointer);
    if (!m_prepared && (m_flow->hasNewPicture() || m_flow->hasSmallPictures()))
        m_reasons.add(DrawReason::Picture);
    if (isWaitingForPhoto())
        return m_running;
    if (!m_prepared && m_reasons.any())
        prepare();
    if (m_prepared && (m_flow->hasNewPicture() || now() >= m_hold_until))
        paint();
    return m_running;
}

void Application::open(const std::filesystem::path & path)
{
    const uint64_t number = ++m_path_number;
    m_drives.run(path, [this, path, number, files = m_options.files, later = m_editor->later()] {
        const bool is_folder = files->isFolder(path);
        later([this, path, number, is_folder](Editor & editor) {
            if (number != m_path_number)
                return;
            m_paths_done = number;
            if (is_folder)
            {
                openFolder(path);
                return;
            }
            m_show_opened = true;
            leaveCrop();
            editor.open(path);
        });
    });
}

void Application::openFolder(const std::filesystem::path & folder)
{
    m_paths_done = ++m_path_number;
    showGallery();
    m_gallery->openFolder(folder, m_explorer->includesSubfolders(folder));
}

void Application::showFolder(const std::filesystem::path & folder)
{
    const bool has_other_photos = !m_gallery->isOnlyHere() && m_gallery->hasSubfolders() != m_explorer->includesSubfolders(folder);
    if (!m_gallery->folder() || m_gallery->isFailed() || m_gallery->showsAll() || has_other_photos ||
        !isSamePath(*m_gallery->folder(), folder))
        openFolder(folder);
}

/// Not the photos of a drive that was removed.
static bool holdsDrives(const std::filesystem::path & folder)
{
    const std::filesystem::path above = folder.parent_path();
    return folder == folder.root_path() || folder == "/mnt" || folder == "/media" || above == "/media" || above == "/run/media";
}

void Application::openLastFolder()
{
    const std::optional<std::filesystem::path> folder = m_explorer->settings().last_folder;
    if (!folder)
        return;
    const uint64_t number = ++m_path_number;
    m_drives.run(*folder, [this, folder = *folder, number, files = m_options.files, later = m_editor->later()] {
        const std::filesystem::path above = folder.has_filename() ? folder.parent_path() : folder.parent_path().parent_path();
        const std::filesystem::path found = files->isFolder(folder) ? folder :
            !holdsDrives(above) && files->isFolder(above) ? above : std::filesystem::path();
        later([this, found, number](Editor &) {
            if (number != m_path_number)
                return;
            m_paths_done = number;
            if (!found.empty())
                openFolder(found);
        });
    });
}

void Application::updatePhotoData()
{
    const int photo = m_gallery->current();
    const bool is_wanted = m_in_gallery ? m_explorer->isInfoShown() || (isLarge() && layout().for_touch) : isOnlyShown();
    const bool is_shown = is_wanted && m_gallery->positionOf(photo) >= 0;
    m_photo_data->show(is_shown ? &m_gallery->photos()[size_t(photo)].stamp : nullptr);
    m_photo_data->update();
}

void Application::clickPhoto(int photo, PhotoClick click)
{
    if (m_gallery->positionOf(photo) < 0) // the cells still show the folder before
        return;
    if (layout().for_touch)
        return m_touch_gallery->tap(photo);
    switch (click)
    {
    case PhotoClick::Select: m_gallery->visit(photo); break;
    case PhotoClick::Open: openPhoto(photo); break;
    case PhotoClick::Toggle: m_gallery->toggle(photo); break;
    case PhotoClick::SelectTo: m_gallery->selectTo(photo, false); break;
    case PhotoClick::AddTo: m_gallery->selectTo(photo, true); break;
    case PhotoClick::Group: m_groups->clickNumber(photo); break;
    case PhotoClick::Enlarge:
        m_gallery->visit(photo);
        m_large->open();
        break;
    }
}

void Application::clickTile(int tile, PhotoClick click)
{
    if (tile >= int(m_gallery->tiles().size()))
        return;
    if (click == PhotoClick::Open || layout().for_touch)
        openFolder(std::filesystem::path(m_gallery->tiles()[size_t(tile)].path));
    else
        m_gallery->visitTile(tile);
}

void Application::clickDay(const PhotoDay & day, bool adds)
{
    layout().for_touch ? m_touch_gallery->tapDay(day) : m_gallery->selectDay(day, adds);
}

void Application::clickStar(int photo, int star)
{
    m_marks->clickStar(photo, star);
}

void Application::clickStar(int star)
{
    m_marks->clickStar(star);
}

void Application::clickFilmstrip(float x)
{
    m_large->clickFilmstrip(x);
}

void Application::pressFilmstrip(float x)
{
    m_large->pressFilmstrip(x);
}

void Application::turnWheelOnFilmstrip(float steps)
{
    m_large->turnWheelOnFilmstrip(steps);
}

void Application::setFilmHeight(float height)
{
    if (m_large) // the slider also tells its first value, while the window is made
        m_large->setFilmHeight(height);
}

void Application::pressLarge(model::Point point)
{
    if (isSideBySide())
        m_side_by_side->leadActive();
    if (m_map.press(pointOnPhoto(point)))
        return;
    if (!isSideBySide())
        m_large->press(point);
    else if (!m_side_by_side->press(point))
        return;
    m_pick = pointOnPhoto(point);
    const std::optional<model::Point> on_canvas = isSideBySide() ? m_side_by_side->onPressed(point) : m_pick;
    if (on_canvas && startZoomFrame(*on_canvas, {point.x - on_canvas->x, point.y - on_canvas->y}))
        return;
    if (!shownView().isFit())
        m_panning = m_pick;
    else if (isLarge() && layout().for_touch)
        m_swipe_start = point;
}

void Application::turnWheelOnLarge(float steps, model::Point point)
{
    const double factor = std::pow(WHEEL_ZOOM, steps);
    isSideBySide() ? m_side_by_side->zoomBy(factor, point) : m_large->zoomBy(factor, point);
}

void Application::tapStar(int star)
{
    if (m_large->takesTap(m_pressed_at))
        clickStar(star);
}

void Application::tapFlag(Action action)
{
    if (m_large->takesTap(m_pressed_at))
        act(action);
}

void Application::sortBy(const std::string & order)
{
    m_filters->sortBy(order);
}

void Application::clickGroup(int photo, GroupClick click)
{
    if (m_gallery->positionOf(photo) >= 0)
        m_touch_gallery->tapGroup(photo, click);
}

void Application::clickBeside(const std::string & name, const Rml::Element & button, float x)
{
    m_side_by_side->pressButton(name, button, x);
}

void Application::clickFilterStar(int star)
{
    m_filters->chooseRating(star);
}

void Application::openPhoto(int photo)
{
    const std::filesystem::path file = m_gallery->photos()[size_t(photo)].stamp.path;
    if (m_in_gallery)
        m_was_large = isLarge() && layout().for_touch;
    m_gallery->visit(photo);
    m_files->photoOpened();
    const core::Document * document = m_editor->document();
    if (document && document->photo().path == file && m_editor->opening().empty())
        m_in_gallery = false;
    else
    {
        m_show_opened = true;
        leaveCrop();
        m_editor->open(file);
    }
    m_reasons.add(DrawReason::Gallery);
}

void Application::openNeighbour(int step)
{
    if (const std::optional<int> photo = m_files->neighbour(step); photo && m_editor->opening().empty())
    {
        m_next_photo->go(step);
        openPhoto(*photo);
    }
}

void Application::showGallery()
{
    m_show_opened = false;
    m_was_large = false;
    m_side_by_side->leave();
    m_large->close();
    if (m_in_gallery)
        return;
    m_help.clear();
    m_dialogs->closeMenu();
    setTool(Tool::None);
    finishKeys();
    m_ui->leaveTextField();
    m_in_gallery = true;
    m_flow->leavePhoto();
    m_reasons.add(DrawReason::Gallery);
}

void Application::showEditor()
{
    if (!m_in_gallery)
        return;
    m_ui->leaveTextField();
    if (m_gallery->current() >= 0)
        return openPhoto(m_gallery->current());
    m_in_gallery = false;
    m_reasons.add(DrawReason::Gallery);
}

void Application::search(const std::string & text)
{
    m_gallery->search(text);
}

void Application::leaveSearch()
{
    if (m_gallery->positionOf(m_gallery->current()) < 0 && m_gallery->currentTile() < 0)
        m_ui->gallery().move(*m_gallery, GridMove::First);
}

void Application::showImported(const core::Job & job, const std::filesystem::path & root)
{
    const auto photos = importedPhotos(job, root);
    if (!photos)
        return;
    m_paths_done = ++m_path_number;
    showGallery();
    m_gallery->showPhotos(photos->folder, photos->has_several_days || m_explorer->includesSubfolders(photos->folder),
        photos->photos.empty() ? std::filesystem::path() : photos->photos.front(),
        photos->has_several_days);
    if (!photos->other_days.empty())
        m_editor->showNotice(alsoImported(photos->other_days));
}

model::Size Application::windowPixels() const
{
    if (m_image_size)
        return *m_image_size;
    model::Size size;
    SDL_GetWindowSizeInPixels(m_window.get(), &size.width, &size.height);
    return size;
}

float Application::windowScale() const
{
    if (m_image_size)
        return m_image_scale;
    if (m_options.scale > 0.0f)
        return m_options.scale;
    const float scale = SDL_GetWindowDisplayScale(m_window.get());
    if (scale <= 0.0f)
        return 1.0f;
    const model::Size size = windowPixels(), smallest = layout().smallest;
    return m_options.fits_scale && size.width > 0 && size.height > 0 ?
        std::min({scale, float(size.width) / smallest.width, float(size.height) / smallest.height}) : scale;
}

void Application::refreshSize()
{
    const model::Size size = windowPixels();
    if (size.width <= 0 || size.height <= 0)
        return;
    m_ui->setSize(size, windowScale());
    if (!m_image_size && size != m_graphics->screen().size())
        m_graphics->screen().resize();
}

void Application::drawToImage(std::optional<model::Size> size, float scale)
{
    m_image_size = size;
    m_image_scale = scale;
    if (size)
        m_graphics->screen().drawToImage(*size);
    else
        m_graphics->screen().drawToWindow();
    refreshSize();
    m_reasons.add(DrawReason::WindowSize);
}

WindowContent Application::content() const
{
    WindowContent content = describeWindow(m_texts, *m_editor, m_view, *m_gallery, m_panel->folded(), m_panel->order());
    const SDL_WindowFlags flags = SDL_GetWindowFlags(m_window.get());
    content.badge = m_options.badge;
    describeCurve(content, m_texts, *m_curve);
    content.help = m_help;
    content.shows_before = m_flow->isUnedited();
    content.tool = m_tool;
    describeCrop(content, m_texts, *m_editor, *m_crop);
    if (const core::Document * document = m_editor->document())
    {
        const auto state = m_editor->shownState();
        content.spot_count = m_texts.counted("spots.count", state->spots.size());
        content.spots_changed = !state->spots.empty();
        describeGradients(content, m_texts, *m_editor, *m_gradients);
        content.crop_changed = content.angle.changed ||
            describeControl(m_texts, *core::findParam(model::ParamId::crop), document, state.get()).changed;
    }
    if (const auto & counts = m_counts.current())
        describeClipping(content, m_texts, *counts);
    if (m_flow->isMissingFringes())
        showAsMissing(content.sections, model::ParamId::fringe_correction, m_texts("lens.not_measurable"));
    if (const core::Document * document = m_editor->document())
    {
        if (document->info().sensor.mosaic.pattern == color::MosaicInfo::PATTERN_LINEAR)
            showAsMissing(content.sections, model::ParamId::highlight_repair, m_texts("detail.finished_colours"));
        if (!document->info().lens.distortion)
            showAsMissing(content.sections, model::ParamId::distortion_correction, m_texts("lens.no_data"));
        if (!document->info().lens.vignetting)
            showAsMissing(content.sections, model::ParamId::vignetting_correction, m_texts("lens.no_data"));
    }
    splitSections(content);
    content.slider = controlNamed(content, m_slider);
    content.fine = controlNamed(content, m_help);
    content.in_gallery = m_in_gallery;
    content.folders_shown = m_explorer->isShown();
    content.info_shown = m_explorer->isInfoShown();
    if (m_in_gallery ? content.info_shown && (!isGalleryCovered() || (isLarge() && layout().for_touch)) : content.is_jpeg)
        describePhotoData(content, m_texts, *m_gallery, *m_photo_data);
    if (isLarge() && (content.info_shown || layout().for_touch) && m_gallery->positionOf(m_gallery->current()) >= 0)
    {
        const GalleryPhoto & photo = m_gallery->photos()[size_t(m_gallery->current())];
        content.large_date = photo.capture_time ? m_texts.date(*photo.capture_time) : std::string();
        content.large_details = photoDetailsLine(m_texts, photo, *m_photo_data);
    }
    for (const auto & part : m_parts)
        part->describe(content);
    content.own_title_bar = m_own_title_bar;
    content.maximised = flags & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN);
    content.active = m_image_size || flags & SDL_WINDOW_INPUT_FOCUS;
    content.title_bar_hovered = m_title_bar.isHovered();
    content.maximise_hovered = m_title_bar.isMaximiseHovered();
    content.maximise_pressed = m_title_bar.isMaximisePressed();
    content.actions = m_actions.states();
    return content;
}

void Application::prepare()
{
    const double start = now();
    shownView().animate(m_last_frame > 0.0 ? start - m_last_frame : 0.0);
    m_last_frame = start;
    m_frame_reasons = m_reasons.take();
    if (m_window_is_outdated)
        reloadWindow();
    if (std::exchange(m_is_large_open, m_in_gallery && isLarge()) && m_in_gallery && !isLarge())
        m_show_opened = m_was_large = false;
    if (m_view_photo != m_editor->photoNumber())
    {
        m_view_photo = m_editor->photoNumber();
        m_flow->startPhoto();
        m_files->photoOpened();
        if (const core::Document * document = m_editor->document())
        {
            m_view.setPhoto(photoSize(*document));
            m_gallery->follow(document->photo());
        }
        if (std::exchange(m_show_opened, false))
            m_in_gallery = false;
        m_panning.reset();
        dropZoomFrame();
        m_ui->dropTypedText();
        setTool(Tool::None);
        m_dialogs->closeMenu();
        m_help.clear();
    }
    m_flow->updateBefore(m_in_gallery, m_tool);
    if (m_tool == Tool::Crop && !m_crop->isOpen()) // its photo was moved meanwhile
        setTool(Tool::None);
    if (!m_in_gallery)
        m_map.follow(m_view);
    m_map.setScale(windowScale());
    m_large->prepare();
    m_side_by_side->prepare();
    if (const Message notice = m_editor->notice(); notice && ((!isLarge() && notice(m_texts) == m_texts("notice.not_in_large_view")) ||
            (!isSideBySide() && (notice(m_texts) == m_texts("notice.not_side_by_side") || notice(m_texts) == m_texts("beside.last_photo")))))
        m_editor->dismissNotice();
    m_explorer->prepare();
    m_dialogs->update();
    if (const bool hides_bars = layout().for_touch && (!m_in_gallery || isGalleryCovered()); std::exchange(m_hides_bars, hides_bars) != hides_bars)
        system::showBars(!hides_bars);
    m_shown_save_state = m_editor->saveState();
    m_ui->show(content());
    m_ui->update();
    m_prepared = true;
    if (isGalleryCovered())
    {
        m_hold_until = 0.0;
        m_ui->gallery().hide(*m_gallery);
        if (isLarge() ? m_large->sync() : m_side_by_side->sync())
            m_ui->update();
        return;
    }
    if (m_in_gallery)
    {
        m_hold_until = 0.0;
        const bool new_rows = m_explorer->sync();
        if (m_ui->gallery().sync(*m_gallery) || new_rows)
            m_ui->update();
        return;
    }
    m_ui->gallery().hide(*m_gallery);
    m_ui->showCurve(m_curve->line());
    if (const model::Size canvas = m_ui->canvasSize(); canvas != m_view.canvas())
    {
        m_view.setCanvas(canvas);
        m_ui->show(content());
        m_ui->update();
    }
    m_hold_until = m_flow->requestPicture(m_tool, isPanning()) ? now() + holdTime(m_window.get()) : 0.0;
    m_flow->requestSmallPictures(m_tool, isPanning());
}

bool Application::isOnlyShown() const
{
    const core::Document * document = m_editor->document();
    return !m_in_gallery && document && document->isOnlyShown();
}

void Application::toggleBefore()
{
    if (isOnlyShown())
        return m_editor->showNotice(simple("notice.jpeg_only_shown"));
    leaveControls();
    m_flow->toggleBefore();
    if (m_flow->isUnedited())
        setTool(Tool::None);
}

void Application::toggleComparison()
{
    if (isOnlyShown())
        return m_editor->showNotice(simple("notice.jpeg_only_shown"));
    leaveControls();
    m_flow->toggleComparison();
    if (m_flow->comparison().isOn())
        setTool(Tool::None);
}

void Application::paint()
{
    if (m_drawing)
        return;
    m_drawing = true;
    m_prepared = false;
    m_flow->takePicture();
    m_flow->takeSmallPictures();
    m_ui->context().Update();
    const auto drawn = m_graphics->draw(windowPixels(), [this] { m_ui->context().Render(); });
    m_drawing = false;
    if (!drawn)
        return fail(drawn.error());
    if (!*drawn)
        return;
    ++m_frames;
    m_large->painted();
    if (m_first_frame == 0.0)
    {
        m_first_frame = system::millisecondsSinceStart();
        logging::info("First frame after {:.0f} ms", m_first_frame);
        if (m_in_gallery) // a photo that is opened at once needs it now, and must not wait for a low priority
            m_workspace->services().background->run(core::WorkKind::Load, common::readLensData);
    }
    if (m_options.log_frames)
        logging::info("Frame {}: {}", m_frames, m_frame_reasons);
}

void Application::drawNow()
{
    if (m_drawing)
        return;
    prepare();
    paint();
}

void Application::leaveScreen()
{
    m_touch->stop();
    stopPointer();
    finishEdits();
    m_explorer->save();
    m_panel->save();
    m_workspace->saveNow();
    m_graphics->leaveWindow();
}

bool SDLCALL Application::watchSystem(void * self, SDL_Event * event)
{
    // Windows does not return to the main loop while a window is resized.
    Application & application = *static_cast<Application *>(self);
    if (event->type == SDL_EVENT_WINDOW_EXPOSED && event->window.data1 == 1 && !application.m_image_size)
    {
        application.refreshSize();
        application.m_reasons.add(DrawReason::WindowSize);
        application.drawNow();
    }
    if (event->type == SDL_EVENT_WILL_ENTER_BACKGROUND)
        application.leaveScreen();
    return true;
}

bool Application::isIgnored(const SDL_Event & event) const
{
    if (!m_options.only_input_from)
        return false;
    const uint32_t wanted = *m_options.only_input_from;
    switch (event.type)
    {
    case SDL_EVENT_MOUSE_MOTION: return event.motion.which != wanted;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: return event.button.which != wanted;
    case SDL_EVENT_MOUSE_WHEEL: return event.wheel.which != wanted;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: return event.key.which != wanted;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
    case SDL_EVENT_WINDOW_FOCUS_LOST: return event.window.data1 != int(wanted);
    default: return false;
    }
}

void Application::handle(SDL_Event & event)
{
    if (isIgnored(event))
        return;
    if (m_wake_up.take(event))
        return;
    const SlowNote note("Handling an input");
    bool only_closes = false;
    m_idle_thumbnails->pause();
    if (event.type == SDL_EVENT_FINGER_DOWN || (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.common.timestamp > 0))
        m_pressed_at = double(event.common.timestamp) / 1e6;
    if (m_touch->take(event))
        return m_reasons.add(DrawReason::Pointer);
    for (const auto & part : m_parts)
        part->handle(event);
    m_place.handle(*m_window, event);
    switch (event.type)
    {
    case SDL_EVENT_QUIT: m_running = false; break;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED: endByUser(); break;
    case SDL_EVENT_KEY_DOWN: handleKey(event); break;
    case SDL_EVENT_KEY_UP:
        m_large->holdKey(false);
        m_side_by_side->holdKey(false);
        [[fallthrough]];
    case SDL_EVENT_TEXT_INPUT:
        RmlSDL::InputEventHandler(&m_ui->context(), m_window.get(), event);
        if (m_ui->isTyping())
            m_reasons.add(DrawReason::Key);
        break;
    case SDL_EVENT_TEXT_EDITING:
        m_ui->editText(event.edit);
        m_reasons.add(DrawReason::Key);
        break;
    case SDL_EVENT_MOUSE_MOTION: handleMotion(event); break;
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event.button.button == SDL_BUTTON_LEFT)
        {
            finishZoomFrame();
            if (m_pick && !isGalleryCovered())
                photoTool().click(*m_pick);
            else if (m_pick && (layout().for_touch ? event.button.clicks == 2 : event.button.clicks <= 1))
                isSideBySide() ? m_side_by_side->click() : m_large->click();
            else if (m_swipe_start)
                swipeTo({event.button.x * SDL_GetWindowPixelDensity(m_window.get()), event.button.y * SDL_GetWindowPixelDensity(m_window.get())});
            stopPointer();
        }
        [[fallthrough]];
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_WHEEL:
        if (event.type != SDL_EVENT_MOUSE_BUTTON_UP)
        {
            only_closes = closePopups();
            hideLabel();
        }
        [[fallthrough]];
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        RmlSDL::InputEventHandler(&m_ui->context(), m_window.get(), event);
        if (only_closes && !isGalleryCovered())
            m_pick.reset();
        if (event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE)
        {
            hideLabel();
            m_label.move(nullptr, now());
        }
        if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_RIGHT)
        {
            const float density = SDL_GetWindowPixelDensity(m_window.get());
            openContextMenu({event.button.x * density, event.button.y * density}, false);
        }
        m_reasons.add(DrawReason::Pointer);
        break;
    case SDL_EVENT_DROP_FILE:
        if (event.drop.data && !m_dialogs->isDialog())
            open(fromUtf8(event.drop.data));
        break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        refreshSize();
        m_reasons.add(DrawReason::WindowSize);
        break;
    case SDL_EVENT_WINDOW_EXPOSED: m_reasons.add(DrawReason::WindowExposed); break;
    case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
        m_title_bar.restorePlacement();
        m_reasons.add(DrawReason::WindowState);
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        m_touch->stop();
        stopPointer();
        hideLabel();
        finishKeys();
        m_large->holdKey(false);
        m_side_by_side->holdKey(false);
        m_dialogs->closeMenu();
        m_reasons.add(DrawReason::WindowState);
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        m_explorer->refreshDrives();
        [[fallthrough]];
    case SDL_EVENT_WINDOW_MAXIMIZED:
    case SDL_EVENT_WINDOW_RESTORED:
    case SDL_EVENT_WINDOW_ENTER_FULLSCREEN: m_reasons.add(DrawReason::WindowState); break;
    default: break;
    }
}

void Application::handleKey(SDL_Event & event)
{
    hideLabel();
    if (event.key.key == SDLK_AC_BACK && (layout().for_touch || system::HAS_BACK_BUTTON))
    {
        if (!event.key.repeat)
            goBack();
        return m_reasons.add(DrawReason::Key);
    }
    if (m_dialogs->isOpen())
    {
        if (!m_dialogs->pressKey(event.key))
            RmlSDL::InputEventHandler(&m_ui->context(), m_window.get(), event);
        m_reasons.add(DrawReason::Key);
        return;
    }
    m_large->holdKey(event.key.repeat);
    m_side_by_side->holdKey(event.key.repeat);
    const std::optional<Action> action = actionFor(event.key);
    if (!action)
        RmlSDL::InputEventHandler(&m_ui->context(), m_window.get(), event);
    else if (!event.key.repeat || action->info().repeats)
        act(*action);
    m_reasons.add(DrawReason::Key);
}

std::optional<Action> Application::actionFor(const SDL_KeyboardEvent & event) const
{
    const KeyPress press = keyPressOf(event);
    const std::optional<Action> action = m_keys.find(press, isSideBySide() ? Scope::SideBySide : isLarge() ? Scope::Large : m_in_gallery ? Scope::Gallery : Scope::Editor,
        m_ui->isTyping());
    if (!action)
        return action;
    const bool is_for_curve = press.key == KeyPress::Left || press.key == KeyPress::Right || press.key == KeyPress::Delete;
    if ((is_for_curve && !m_in_gallery && m_ui->isOnCurve()) || (*action == "finish_crop" && m_tool != Tool::Crop) ||
        ((press.key == KeyPress::Return || press.key == ' ') && m_ui->isOnButton()))
        return std::nullopt;
    if (*action == "recycle" && m_tool == Tool::Spots)
        return Action("remove_spot");
    if (*action == "recycle" && m_tool == Tool::Gradients)
        return Action("remove_gradient");
    if (*action == "recycle" && isSideBySide())
        return Action("take_out");
    return action;
}

void Application::handleMotion(SDL_Event & event)
{
    const float density = SDL_GetWindowPixelDensity(m_window.get());
    const model::Point pointer{event.motion.x * density, event.motion.y * density};
    const Rml::Element * before = m_ui->context().GetHoverElement();
    RmlSDL::InputEventHandler(&m_ui->context(), m_window.get(), event);
    if (event.motion.state == 0)
    {
        m_label.move(m_ui->labelledControl(), now());
        if (!m_label.isShown())
            m_ui->hideLabel();
    }
    if (m_curve->isDragging())
        m_curve->move(m_ui->pointerOnCurve(pointer.x, pointer.y));
    else if (m_editor->isChanging())
        m_editor->moveSlider(m_ui->pointerOnSlider(pointer));
    m_ui->gallery().moveFrame(pointer);
    m_large->dragFilmstrip(pointer.x);
    const model::Point point = pointOnPhoto(pointer);
    for (PhotoTool * tool : m_photo_tools)
        if (tool->isDragging())
            tool->move(point);
        else if (tool == &photoTool() && event.motion.state == 0)
            m_ui->showToolCursor(tool->cursorAt(point));
    if (m_flow->comparison().line().move(point.x))
        m_reasons.add(DrawReason::Pointer);
    if (m_pick && std::hypot(point.x - m_pick->x, point.y - m_pick->y) > CLICK_DISTANCE * windowScale())
        m_pick.reset();
    moveZoomFrame(pointer);
    if (m_panning && !m_pick)
    {
        shownView().pan(point.x - m_panning->x, point.y - m_panning->y);
        m_panning = point;
        m_reasons.add(DrawReason::Zoom);
    }
    const bool drags_ui = event.motion.state != 0 && !isMoving() && !m_curve->isDragging() && !m_crop->isDragging() &&
        !m_flow->comparison().line().isDragging();
    if (before != m_ui->context().GetHoverElement() || drags_ui)
        m_reasons.add(DrawReason::Pointer);
}

void Application::stopPointer()
{
    m_ui->gallery().endFrame(*m_gallery);
    dropZoomFrame();
    m_curve->release();
    m_editor->releaseSlider();
    m_slider.clear();
    for (PhotoTool * tool : m_photo_tools)
        tool->release();
    m_flow->comparison().line().release();
    m_large->releaseFilmstrip();
    if (m_panning)
        m_reasons.add(DrawReason::Zoom);
    m_panning.reset();
    m_pick.reset();
    m_swipe_start.reset();
}

void Application::takeHold()
{
    m_curve->takeHold();
    for (PhotoTool * tool : m_photo_tools)
        tool->takeHold();
}

bool Application::startZoomFrame(model::Point on_canvas, model::Point canvas_corner)
{
    if (!(SDL_GetModState() & SDL_KMOD_SHIFT))
        return false;
    m_zoom_frame = ZoomFrame{canvas_corner, on_canvas, on_canvas};
    return true;
}

void Application::moveZoomFrame(model::Point pointer)
{
    if (!m_zoom_frame || m_pick)
        return;
    m_zoom_frame->end = {pointer.x - m_zoom_frame->canvas_corner.x, pointer.y - m_zoom_frame->canvas_corner.y};
    PixelRect area = shownView().areaBetween(m_zoom_frame->start, m_zoom_frame->end);
    area.x += m_zoom_frame->canvas_corner.x;
    area.y += m_zoom_frame->canvas_corner.y;
    m_ui->showZoomFrame(area);
    m_reasons.add(DrawReason::Pointer);
}

void Application::finishZoomFrame()
{
    if (m_zoom_frame && !m_pick)
    {
        const PixelRect area = shownView().areaBetween(m_zoom_frame->start, m_zoom_frame->end);
        const float smallest = SMALLEST_ZOOM_FRAME * windowScale();
        isSideBySide() ? m_side_by_side->zoomToArea(area, smallest) : shownView().zoomToArea(area, smallest);
        m_reasons.add(DrawReason::Zoom);
    }
    dropZoomFrame();
}

bool Application::dropZoomFrame()
{
    if (!m_zoom_frame)
        return false;
    m_zoom_frame.reset();
    m_ui->showZoomFrame(std::nullopt);
    m_reasons.add(DrawReason::Pointer);
    return true;
}

void Application::takeBackPointer()
{
    finishKeys();
    for (PhotoTool * tool : m_photo_tools)
        tool->cancelDrag();
    m_flow->comparison().line().cancelDrag();
    m_editor->cancelChange();
    stopPointer();
}

void Application::pinch(const TouchAction & action)
{
    if (isSideBySide())
        m_side_by_side->pinch(action.factor, action.start, action.point);
    else if (isLarge())
        m_large->pinch(action.factor, action.start, action.point);
    else if (!m_in_gallery && m_editor->document() && m_tool != Tool::Crop)
        m_view.pinch(action.factor, pointOnPhoto(action.start), pointOnPhoto(action.point));
    m_reasons.add(DrawReason::Zoom);
}

void Application::endPinch()
{
    m_view.letGo();
    shownView().letGo();
    m_reasons.add(DrawReason::Zoom);
}

void Application::swipeTo(model::Point end)
{
    const float right = end.x - m_swipe_start->x, down = end.y - m_swipe_start->y;
    if (isLarge() && std::abs(right) >= SWIPE_DISTANCE * windowScale() && std::abs(right) > 1.5f * std::abs(down))
        act(right < 0.0f ? Action("large_next") : Action("large_previous"));
}

bool Application::holdFinger(model::Point point)
{
    if (const int photo = layout().for_touch && m_in_gallery && !isGalleryCovered() && !m_dialogs->isOpen() ?
            m_ui->gallery().photoAt(m_ui->context().GetElementAtPoint({point.x, point.y})) : -1;
        photo >= 0 && m_gallery->positionOf(photo) >= 0)
    {
        m_touch_gallery->hold(photo);
        m_reasons.add(DrawReason::Pointer);
        return true;
    }
    openContextMenu(point, true);
    if (!m_dialogs->isMenu())
        return false;
    closePopups();
    hideLabel();
    m_reasons.add(DrawReason::Pointer);
    return true;
}

void Application::connectTouch()
{
    const SDL_MouseID mouse = m_options.only_input_from.value_or(SDL_TOUCH_MOUSEID);
    const SDL_WindowID window = SDL_GetWindowID(m_window.get());
    const auto place = std::make_shared<model::Point>();
    const auto move = [this, mouse, window, place](model::Point point) {
        const float density = SDL_GetWindowPixelDensity(m_window.get());
        *place = {point.x / density, point.y / density};
        SDL_Event event{.motion = {.type = SDL_EVENT_MOUSE_MOTION, .windowID = window, .which = mouse, .state = SDL_BUTTON_LMASK,
            .x = place->x, .y = place->y}};
        handle(event);
    };
    const auto button = [this, mouse, window, place](bool is_down, int clicks) {
        SDL_Event event{.button = {.type = is_down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP, .windowID = window,
            .which = mouse, .button = SDL_BUTTON_LEFT, .down = is_down, .clicks = Uint8(clicks), .x = place->x, .y = place->y}};
        handle(event);
    };
    const TouchInput::Gestures gestures{[this] { takeHold(); }, [this] { takeBackPointer(); }, [this](const TouchAction & action) { pinch(action); },
        [this] { endPinch(); }, [this](model::Point point) { return holdFinger(point); },
        [this] { return m_settings->now().slider_hold; },
        [this](float distance) { return m_large->scrollFilmstrip(distance); }};
    const TouchInput::Targets targets{[this](model::Point point) {
        const CurvePointer pointer = m_ui->pointerOnCurve(point.x, point.y);
        return findPoint(m_curve->points(), pointer) || findOnLine(m_curve->line(), pointer) ? TouchTarget::Grab : TouchTarget::Scroll;
    }, [this](model::Point point) {
        return photoTool().canGrab(pointOnPhoto(point)) ? TouchTarget::GrabOnPhoto : TouchTarget::Photo;
    }};
    m_touch = std::make_unique<TouchInput>(m_ui->context(), TouchInput::Mouse{move, button}, gestures, targets);
}

void Application::setTool(Tool tool, bool keep)
{
    const core::Document * document = m_editor->document();
    if (tool != Tool::None && isOnlyShown())
        m_editor->showNotice(simple("notice.jpeg_only_shown"));
    if (m_in_gallery || !document || !document->checkEditable())
        tool = Tool::None;
    m_pick.reset();
    if (tool == m_tool)
        return;
    const bool changes_panel = std::ranges::any_of(std::array{tool, m_tool}, [](Tool one) { return one == Tool::Crop || one == Tool::Gradients; });
    if (changes_panel)
        stopPointer();
    leaveControls();
    if (changes_panel)
        m_ui->leavePanel();
    photoTool().stop(keep);
    m_flow->startTool();
    m_tool = tool;
    if (!photoTool().start())
        m_tool = Tool::None;
    if (m_tool == Tool::Crop || m_tool == Tool::Spots || m_tool == Tool::Gradients)
        m_panel->closeGroup();
}

model::Point Application::pointOnPhoto(model::Point point) const
{
    return isSideBySide() ? m_side_by_side->onActive(point) : isLarge() ? m_large->onCanvas(point) : m_ui->canvasPoint(point.x, point.y);
}

PhotoTool & Application::photoTool()
{
    return *m_photo_tools[size_t(m_tool)];
}

void Application::leaveCrop()
{
    if (m_tool == Tool::Crop)
        setTool(Tool::None);
}

void Application::turn(int quarters)
{
    if (m_tool == Tool::Crop)
        m_crop->turn(quarters);
    else
        m_editor->turn(quarters);
}

void Application::pickWhiteBalance(model::Point point)
{
    const core::Document * document = m_editor->document();
    const std::optional<model::Point> on_photo = m_view.photoPoint(point);
    if (!document || !on_photo || !m_flow->showsPhoto())
        return;
    if (!m_flow->hasGeometry(document->geometry()))
        return m_editor->showNotice(simple("notice.photo_has_changed"));
    const double radius = PICK_RADIUS * windowScale() / m_view.zoom() /
        document->info().sensor.linearization.active_area.w;
    m_editor->pickWhiteBalance(document->revision(), *on_photo, float(std::min(radius, 1.0)));
}

void Application::addActions()
{
    using Behaviour = Actions::Behaviour;
    m_actions.add("open_folder", {[this] { choosePath(true); }});
    m_actions.add("open_photo", {[this] { choosePath(false); }});
    m_actions.add("show_gallery", {.run = [this] { leaveEditor(); }, .is_on = [this] { return m_in_gallery; }});
    m_actions.add("show_editor", {.run = [this] { showEditor(); }, .is_on = [this] { return !m_in_gallery; }});
    m_actions.add("undo", {.run = [this] { undo(); },
        .is_enabled = [this] { return m_in_gallery ? m_steps->canUndo() : m_crop->isOpen() ? m_crop->undoSetting().has_value() : m_editor->undoStep() != nullptr; }});
    m_actions.add("redo", {.run = [this] { redo(); },
        .is_enabled = [this] { return m_in_gallery ? m_steps->canRedo() : m_crop->isOpen() ? m_crop->redoSetting().has_value() : m_editor->redoStep() != nullptr; }});
    m_actions.add("show_history", {.run = [this] { showHistory(); }, .is_enabled = [this] { return canShowHistory(); }});
    m_actions.add("cancel", {[this] { cancel(); }});
    m_actions.add("dismiss_notice", {[this] { m_editor->dismissNotice(); }});
    m_actions.add("full_screen", {.run = [this] { toggleFullScreen(); },
        .is_on = [this] { return (SDL_GetWindowFlags(m_window.get()) & SDL_WINDOW_FULLSCREEN) != 0; }});
    m_actions.add("minimise", {[this] { SDL_MinimizeWindow(m_window.get()); }});
    m_actions.add("maximise", {[this] { toggleMaximised(); }});
    m_actions.add("close", {[this] { endByUser(); }});

    m_actions.add("search", {[this] {
        if (m_in_gallery && m_touch_gallery->closeSearch())
            return;
        showGallery();
        m_touch_gallery->startSearch();
        prepare();
        m_ui->focusSearch();
    }});
    m_actions.add("open_selected", {[this] {
        if (m_explorer->openRow())
            return;
        if (m_gallery->currentTile() >= 0)
            clickTile(m_gallery->currentTile(), PhotoClick::Open);
        else if (m_gallery->positionOf(m_gallery->current()) >= 0)
            openPhoto(m_gallery->current());
    }});
    const auto open = [this](int step) {
        return Behaviour{.run = [this, step] { openNeighbour(step); },
            .is_enabled = [this, step] { return m_files->neighbour(step).has_value(); }};
    };
    m_actions.add("previous", open(-1));
    m_actions.add("next", open(1));
    m_actions.add("zoom_fit", {.run = [this] { zoomTo(0.0); }, .is_on = [this] { return m_view.isFit(); }});
    m_actions.add("zoom_full", {.run = [this] { zoomTo(1.0); },
        .is_on = [this] { return !m_view.isFit() && std::abs(m_view.zoom() - 1.0) < 1e-6; }});
    m_actions.add("toggle_zoom", {[this] { zoomTo(m_view.isFit() ? 1.0 : 0.0); }});
    m_actions.add("mark_clipping", {.run = [this] {
            m_marks_clipping = !m_marks_clipping;
            m_graphics->markClipping(m_marks_clipping);
        },
        .is_on = [this] { return m_marks_clipping; }});
    m_actions.add("show_before", {.run = [this] {
            if (m_tool != Tool::Crop)
                toggleBefore();
        },
        .is_on = [this] { return m_flow->isUnedited(); },
        .is_enabled = [this] { return m_flow->isEdited(); }});
    m_actions.add("compare", {.run = [this] {
            if (m_tool != Tool::Crop)
                toggleComparison();
        },
        .is_on = [this] { return m_flow->comparison().isOn(); },
        .is_enabled = [this] { return m_flow->comparison().isOn() || m_flow->isEdited(); }});

    const auto can_change = [this] { return m_editor->document() && m_editor->document()->checkEditable(); };
    m_actions.add("reset_all", {.run = [this] {
            leaveCrop();
            m_editor->resetAll();
        },
        .is_enabled = can_change});
    m_actions.add("pick_white_balance", {.run = [this] { setTool(m_tool == Tool::Picker ? Tool::None : Tool::Picker); },
        .is_on = [this] { return m_tool == Tool::Picker; }});
    m_actions.add("auto_white_balance", {.run = [this] { m_editor->autoWhiteBalance(); },
        .is_enabled = [this] { return !m_editor->isMeasuring(); }});
    m_actions.add("turn_left", {[this] { turn(-1); }});
    m_actions.add("turn_right", {[this] { turn(1); }});
    m_actions.add("adjust", {.run = [this] { setTool(Tool::None); }, .is_on = [this] { return m_tool == Tool::None || m_tool == Tool::Picker; }});
    m_actions.add("crop", {.run = [this] { setTool(Tool::Crop); },
        .is_on = [this] { return m_tool == Tool::Crop; },
        .is_enabled = can_change});
    m_actions.add("toggle_crop", {[this] { setTool(m_tool == Tool::Crop ? Tool::None : Tool::Crop); }});
    m_actions.add("spots", {.run = [this] { setTool(Tool::Spots); },
        .is_on = [this] { return m_tool == Tool::Spots; },
        .is_enabled = can_change});
    m_actions.add("toggle_spots", {[this] { setTool(m_tool == Tool::Spots ? Tool::None : Tool::Spots); }});
    m_actions.add("toggle_circles", {.run = [this] {
            if (m_tool == Tool::Spots)
                m_spots->toggleCircles();
            else if (m_tool == Tool::Gradients)
                m_gradients->toggleLines();
        },
        .is_on = [this] { return m_tool == Tool::Gradients ? m_gradients->showsLines() : m_spots->showsCircles(); }});
    m_actions.add("remove_spot", {.run = [this] { m_spots->removeSelected(); },
        .is_enabled = [this] { return m_spots->selected().has_value(); }});
    m_actions.add("gradients", {.run = [this] { setTool(Tool::Gradients); },
        .is_on = [this] { return m_tool == Tool::Gradients; },
        .is_enabled = can_change});
    m_actions.add("toggle_gradients", {[this] { setTool(m_tool == Tool::Gradients ? Tool::None : Tool::Gradients); }});
    const auto addShape = [this](Action action, GradientShape shape) {
        m_actions.add(action, {.run = [this, shape] { m_gradients->chooseShape(shape); },
            .is_on = [this, shape] { return m_gradients->chosenShape() == shape; },
            .is_enabled = [this] { return m_gradients->canAdd(); }});
    };
    addShape("draw_linear_gradient", GradientShape::Linear);
    addShape("draw_radial_gradient", GradientShape::Radial);
    m_actions.add("gradient_outside", {.run = [this] { m_gradients->turnInsideOut(); },
        .is_on = [this] { return m_gradients->worksOutside(); }});
    m_actions.add("remove_gradient", {.run = [this] { m_gradients->removeSelected(); },
        .is_enabled = [this] { return m_gradients->selected().has_value(); }});
    m_actions.add("swap_crop_sides", {.run = [this] { m_crop->swapSides(); },
        .is_enabled = [this] { return m_crop->isOpen() && m_crop->ratio() != CropRatio::Square; }});
    m_actions.add("reset_crop", {.run = [this] { m_crop->reset(); }, .is_enabled = [this] { return m_crop->canReset(); }});
    m_actions.add("cancel_crop", {[this] { setTool(Tool::None, false); }});
    m_actions.add("finish_crop", {[this] { leaveCrop(); }});

    m_explorer->addActions(m_actions);
    m_actions.add("menu", {[this] { openMenuByKey(); }});
    for (const auto & part : m_parts)
        part->addActions(m_actions);
}

void Application::undo()
{
    if (m_in_gallery)
    {
        if (!m_ui->isTyping())
            m_steps->undo();
    }
    else if (!m_ui->dropTypedText())
        m_tool == Tool::Crop ? m_crop->undo() : m_editor->undo();
}

void Application::redo()
{
    if (!m_in_gallery)
        m_tool == Tool::Crop ? m_crop->redo() : m_editor->redo();
    else if (!m_ui->isTyping())
        m_steps->redo();
}

bool Application::canShowHistory() const
{
    const core::Document * document = m_editor->document();
    return !m_in_gallery && m_tool != Tool::Crop && document && document->checkEditable() && document->history().entries().size() > 1;
}

void Application::showHistory()
{
    leaveControls();
    if (Rml::Element * button = m_ui->document().GetElementById("history-button"); button && canShowHistory())
        m_dialogs->showLiveList(*button, [this] {
            const core::Document * document = m_editor->document();
            return document ? historyItems(m_texts, *document, [this](size_t position) { m_editor->goTo(position); }) :
                std::vector<MenuItem>();
        });
}

void Application::zoomTo(double zoom)
{
    if (!m_in_gallery && m_tool != Tool::Crop) // it always shows the whole photo
        m_view.zoomTo(zoom, {m_view.canvas().width * 0.5f, m_view.canvas().height * 0.5f});
}

bool Application::closeView()
{
    if (m_ui->gallery().cancelFrame(*m_gallery))
        return true;
    if (dropZoomFrame())
        m_pick.reset();
    else if (isSideBySide())
        m_side_by_side->close();
    else if (isLarge())
        m_large->close();
    else
        return false;
    return true;
}

bool Application::endStep(bool keeps_crop)
{
    if (std::ranges::any_of(m_photo_tools, &PhotoTool::cancelDrag) || m_gradients->dropShape())
        return true;
    if (m_editor->isChanging())
        m_editor->cancelChange();
    else if (!m_help.empty())
        m_help.clear();
    else if (!m_in_gallery && m_flow->isUnedited())
        toggleBefore();
    else if (m_flow->comparison().isOn())
        m_flow->stopComparison();
    else if (m_tool != Tool::None && m_tool != Tool::Crop)
        setTool(Tool::None);
    else if (m_tool == Tool::Crop && !m_ui->isTyping())
        setTool(Tool::None, keeps_crop);
    else if (!m_in_gallery && m_tool != Tool::Crop && m_curve->selected())
        m_curve->deselect();
    else
        return !m_in_gallery && m_tool == Tool::None && m_panel->closeGroup();
    return true;
}

void Application::cancel()
{
    if (closeView() || (m_in_gallery && m_explorer->leave()) || endStep(false))
        return;
    if (m_in_gallery && !m_ui->isTyping() && m_gallery->selectedCount() > 1)
        m_gallery->select(m_gallery->current());
    else if (m_in_gallery && (m_ui->isTyping() || !m_gallery->searchText().empty()))
    {
        search({});
        m_ui->leaveTextField();
    }
    else if (m_ui->isTyping())
    {
        m_ui->dropTypedText();
        m_ui->leaveTextField();
    }
    else if (SDL_GetWindowFlags(m_window.get()) & SDL_WINDOW_FULLSCREEN)
        toggleFullScreen();
    else if (!m_import->dismissNotice())
        m_editor->dismissNotice();
}

void Application::leaveEditor()
{
    const bool was_large = !m_in_gallery && m_was_large;
    showGallery();
    if (was_large)
        m_large->open();
}

void Application::goBack()
{
    if (m_dialogs->isOpen())
    {
        SDL_Event escape{.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_ESCAPE, .down = true}};
        return handleKey(escape);
    }
    if (!m_in_gallery && m_ui->isTyping())
        return m_ui->leaveTextField();
    if (isLarge() && layout().for_touch && m_explorer->isInfoShown())
        return m_explorer->toggleInfo();
    if (closeView() || endStep(true))
        return;
    if (!m_in_gallery)
        leaveEditor();
    else if (!layout().for_touch && (m_ui->isTyping() || !m_gallery->searchText().empty() || m_gallery->selectedCount() > 1))
        cancel();
    else if (!m_touch_gallery->goBack())
        system::goToBackground();
}

void Application::toggleFullScreen()
{
    const bool entering = !(SDL_GetWindowFlags(m_window.get()) & SDL_WINDOW_FULLSCREEN);
    if (entering)
        m_title_bar.savePlacement();
    SDL_SetWindowFullscreen(m_window.get(), entering);
}

void Application::toggleMaximised()
{
    if (const SDL_WindowFlags flags = SDL_GetWindowFlags(m_window.get()); flags & SDL_WINDOW_FULLSCREEN)
        toggleFullScreen();
    else if (flags & SDL_WINDOW_MAXIMIZED)
        SDL_RestoreWindow(m_window.get());
    else
        SDL_MaximizeWindow(m_window.get());
}

PathAnswer Application::answerLater(std::function<void(std::filesystem::path)> chosen)
{
    return [this, later = m_editor->later(), chosen = std::move(chosen)](const auto & answer) {
        later([this, answer, chosen](Editor & editor) {
            if (!answer)
            {
                logError("The dialog for files did not open", answer.error());
                const Message problem = simple(answer.error().code == model::ErrorCode::Unsupported ? "notice.place_without_path" :
                    "notice.no_file_dialog");
                if (m_dialogs->isDialog())
                    m_dialogs->tell(problem);
                else
                    editor.showNotice(problem);
            }
            else if (*answer)
                chosen(**answer);
        });
    };
}

void Application::choosePath(bool folder)
{
    const std::filesystem::path start = m_gallery->folder().value_or(std::filesystem::path());
    PathAnswer answer = answerLater([this](const std::filesystem::path & path) { open(path); });
    if (folder)
        chooseFolder(m_window.get(), start, m_dialog_open, std::move(answer));
    else
        chooseFile(m_window.get(), start, m_dialog_open, {m_texts("dialog.photos"), openedExtensions(), m_texts("dialog.all_files")},
            std::move(answer));
}

bool Application::finishEdits()
{
    leaveControls();
    leaveCrop();
    return !m_editor->isChanging();
}

void Application::openContextMenu(model::Point point, bool with_finger)
{
    if (m_dialogs->isOpen())
        return;
    m_dialogs->setForFingers(with_finger);
    Rml::Element * element = m_ui->context().GetElementAtPoint({point.x, point.y});
    if (isSideBySide())
        m_side_by_side->openMenu(point);
    else if (!showSectionMenu(element, point))
        m_files->openMenu(element, point);
}

void Application::openMenuByKey()
{
    m_dialogs->setForFingers(false);
    if (isSideBySide())
        return m_side_by_side->openMenuByKey();
    if (Rml::Element * focus = m_ui->context().GetFocusElement())
    {
        const Rml::Vector2f middle = focus->GetAbsoluteOffset(Rml::BoxArea::Border) +
            focus->GetBox().GetSize(Rml::BoxArea::Border) * 0.5f;
        if (showSectionMenu(focus, {middle.x, middle.y}))
            return;
    }
    leaveCrop();
    m_editor->finishKeys();
    m_files->openMenuByKey();
}

bool Application::showSectionMenu(Rml::Element * element, model::Point place)
{
    std::vector<MenuItem> items = m_panel->menuOf(element);
    if (items.empty() || m_editor->isChanging())
        return false;
    leaveControls();
    m_dialogs->showMenu(std::move(items), place);
    return true;
}

bool Application::isWaitingForPhoto()
{
    const bool is_next_opening = m_view_photo != 0 && !m_editor->document() && !m_editor->opening().empty();
    if (m_in_gallery || (!m_editor->isFollowing() && !is_next_opening))
    {
        m_waiting_since.reset();
        return false;
    }
    if (!m_waiting_since)
        m_waiting_since = now();
    return now() - *m_waiting_since < LONGEST_WAIT;
}

void Application::act(Action action)
{
    if (action != "cancel")
    {
        m_ui->gallery().endFrame(*m_gallery);
        dropZoomFrame();
    }
    if (isSideBySide() && !worksSideBySide(action) && !(layout().for_touch && action == "undo"))
        return m_editor->showNotice(simple("notice.not_side_by_side"));
    if (isLarge() && !action.info().in_large)
        return m_editor->showNotice(simple("notice.not_in_large_view"));
    m_actions.run(action);
}

std::optional<SliderTarget> Application::targetOf(const std::string & param) const
{
    if (const auto id = idOf(param))
        return *id;
    const LocalControl * local = findLocalControl(param);
    const std::optional<size_t> gradient = m_gradients->selected();
    return local && gradient && m_tool == Tool::Gradients ? std::optional<SliderTarget>({*local, *gradient}) : std::nullopt;
}

void Application::setGradientNumber(const LocalControl & control, float value)
{
    const std::optional<size_t> index = m_gradients->selected();
    if (!index || m_tool != Tool::Gradients)
        return;
    core::LocalAdjustmentChange change;
    if (control.field)
        change.settings = {{control.info.id, value}};
    else
        change.feather = value / 100.0f;
    m_editor->changeGradient(*index, std::move(change));
}

void Application::pressSlider(const std::string & param, float pointer, float half_thumb)
{
    if (const auto target = targetOf(param))
    {
        m_editor->pressSlider(*target, pointer, half_thumb);
        m_slider = m_editor->isChanging() ? param : std::string();
    }
}

void Application::resetControl(const std::string & param)
{
    if (const auto id = idOf(param))
        m_editor->reset(*id);
    else if (const LocalControl * local = findLocalControl(param))
        setGradientNumber(*local, local->standard());
    m_crop->remember();
}

void Application::choose(const std::string & param, const std::string & choice)
{
    if (const auto id = idOf(param))
        m_editor->set(*id, core::findParam(*id)->type == core::ParamType::Switch ? model::ParamValue(choice == SWITCH_ON) : choice);
}

void Application::toggleHelp(const std::string & topic)
{
    m_help = m_help == topic ? std::string() : topic;
}

void Application::toggleSection(const std::string & id)
{
    leaveControls();
    m_panel->toggleSection(id);
}

void Application::openGroup(const std::string & id)
{
    if (m_tool == Tool::Crop)
        return;
    leaveControls();
    setTool(Tool::None);
    m_panel->openGroup(id);
}

void Application::resetGroup(const std::string & id)
{
    m_editor->reset(settingsOfGroup(id));
}

void Application::resizeSpot(int steps)
{
    m_spots->resizeSelected(float(steps));
}

void Application::leaveControls()
{
    finishKeys();
    m_ui->leaveTextField();
    m_help.clear();
    hideLabel();
}

void Application::chooseCurveBackground(const std::string & name)
{
    if (const auto background = findCurveBackground(name))
        m_curve->setBackground(*background);
    m_flow->showTones();
}

bool Application::closePopups()
{
    return !m_ui->isInHelp() && !std::exchange(m_help, {}).empty();
}

void Application::hideLabel()
{
    m_label.dismiss();
    m_ui->hideLabel();
}

void Application::openList(const std::string & name, Rml::Element & button)
{
    m_help.clear();
    const core::ParamInfo * info = core::findParam(name);
    if (!info)
    {
        for (const auto & part : m_parts)
            if (part->openList(name, button))
                return;
        return;
    }
    std::vector<MenuItem> items;
    const Control control = describeControl(m_texts, *info, m_editor->document(), m_editor->shownState().get());
    for (const ControlChoice & choice : control.choices)
        items.push_back({.label = choice.label, .action = [this, name, choice] { choose(name, choice.name); },
            .keys = choice.note, .is_chosen = choice.chosen, .is_enabled = !choice.missing});
    for (const auto & part : m_parts)
        part->extendList(info->id, items);
    if (!items.empty())
        m_dialogs->showList(button, std::move(items));
}

void Application::enterText(const std::string & param, const std::string & text)
{
    const LocalControl * local = findLocalControl(param);
    const core::ParamInfo * info = local ? &local->info : core::findParam(param);
    if (!info)
        return;
    const std::optional<float> value = parseNumber(*info, text);
    const core::NumberRange * range = rangeOf(*info);
    if (!value)
        m_editor->showNotice(notANumber(text));
    else if (range && (*value < range->min || *value > range->max))
        m_editor->showNotice(outOfRange(*info));
    else if (local)
        setGradientNumber(*local, *value);
    else
    {
        m_editor->set(info->id, *value);
        m_crop->remember();
    }
}

void Application::stepByKey(const std::string & param, int direction)
{
    if (const auto target = targetOf(param))
        m_editor->stepByKey(*target, direction);
}

void Application::finishKeys()
{
    if (!m_editor)
        return;
    m_editor->finishKeys();
    m_crop->remember();
}

void Application::pressCurve(const CurvePointer & pointer)
{
    m_curve->press(pointer);
}

void Application::doubleClickCurve()
{
    m_curve->doubleClick();
}

void Application::stepCurveByKey(int right, int up)
{
    m_curve->stepByKey({float(right), float(up)});
}

void Application::selectCurvePoint(int step)
{
    m_curve->selectNext(step);
}

void Application::removeCurvePoint()
{
    m_curve->removeSelected();
}

void Application::pressPhoto(model::Point point)
{
    if (m_tool != Tool::Crop && m_map.press(point))
        return;
    if (const model::Point corner = m_ui->canvasPoint(0.0f, 0.0f); m_tool != Tool::Crop && m_editor->document() &&
        startZoomFrame(point, {-corner.x, -corner.y}))
    {
        m_pick = point;
        return;
    }
    if (photoTool().press(point))
        return;
    if (!m_view.isFit())
        m_panning = point;
    if (photoTool().takesClicks())
        m_pick = point;
}

void Application::pressCompareLine(model::Point point)
{
    m_flow->comparison().line().press(point.x);
}

void Application::centreCompareLine()
{
    m_flow->comparison().line().centre();
}

void Application::chooseCropRatio(const std::string & name)
{
    if (const auto ratio = findCropRatio(name))
        m_crop->chooseRatio(*ratio);
}

void Application::doubleClickPhoto(model::Point point)
{
    if (photoTool().takesClicks())
        return;
    m_panning.reset();
    if (m_editor->document())
        m_view.zoomTo(m_view.isFit() ? 1.0 : 0.0, point);
}

void Application::turnWheel(float steps, model::Point point)
{
    if (photoTool().turnWheel(steps, point))
        return;
    if (m_editor->document())
        m_view.zoomBy(std::pow(WHEEL_ZOOM, steps), point);
}
}
