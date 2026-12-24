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
#include <rawio/jpeg_files.h>
#include <render/image_version.h>
#include <render/lens_measurement.h>
#include "app/folder_dialog.h"
#include "app/resources.h"
#include "app/screen_notes.h"
#include "logic/history_list.h"
#include "logic/log_error.h"
#include "logic/messages.h"
#include "logic/photo_formats.h"
#include "system/system.h"

namespace desktop
{
namespace
{
constexpr model::Size WANTED_SIZE{1600, 900};
constexpr model::Size SMALLEST_SIZE{820, 520};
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

uint32_t specialKey(SDL_Keycode key)
{
    switch (key)
    {
    case SDLK_F11: return KeyPress::F11;
    case SDLK_KP_ENTER: return KeyPress::Return;
    case SDLK_LEFT: return KeyPress::Left;
    case SDLK_RIGHT: return KeyPress::Right;
    case SDLK_UP: return KeyPress::Up;
    case SDLK_DOWN: return KeyPress::Down;
    case SDLK_PAGEUP: return KeyPress::PageUp;
    case SDLK_PAGEDOWN: return KeyPress::PageDown;
    case SDLK_HOME: return KeyPress::Home;
    case SDLK_END: return KeyPress::End;
    case SDLK_F1: return KeyPress::F1;
    case SDLK_F2: return KeyPress::F2;
    case SDLK_F10: return KeyPress::F10;
    case SDLK_APPLICATION: return KeyPress::Menu;
    case SDLK_DELETE: return KeyPress::Delete;
    case SDLK_KP_0: return '0';
    case SDLK_KP_1: return '1';
    case SDLK_KP_2: return '2';
    case SDLK_KP_3: return '3';
    case SDLK_KP_4: return '4';
    case SDLK_KP_5: return '5';
    default: return key;
    }
}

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
    SDL_RemoveEventWatch(watchResize, this);
    if (m_ui)
        m_ui->leaveTextField();
    // The renderer can wait for an image of the window, and both need the device.
    if (m_graphics && m_graphics->display())
        m_graphics->display()->stop();
    m_report.reset();
    m_screen_colours.reset();
    m_import.reset();
    m_rename.reset();
    m_export.reset();
    m_files.reset();
    m_marks.reset();
    m_filters.reset();
    m_idle_thumbnails.reset();
    m_sharpness.reset();
    m_presets.reset();
    m_settings.reset();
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
    m_spots.reset();
    m_editor.reset();
    m_program.reset();
    m_renderer.reset();
}

bool Application::createWindow()
{
    if (!m_options.focus)
        SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
    const SDL_DisplayID display = SDL_GetPrimaryDisplay();
    const float scale = m_options.scale > 0.0f ? m_options.scale : std::max(1.0f, SDL_GetDisplayContentScale(display));
    model::Size size = m_options.window;
    if (size.width <= 0 || size.height <= 0)
    {
        SDL_Rect usable{0, 0, WANTED_SIZE.width, WANTED_SIZE.height};
        SDL_GetDisplayUsableBounds(display, &usable);
        size = {std::min(int(WANTED_SIZE.width * scale), usable.w * 95 / 100),
                std::min(int(WANTED_SIZE.height * scale), usable.h * 90 / 100)};
    }
    m_window.reset(SDL_CreateWindow("PixelLight", size.width, size.height,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN));
    if (!m_window)
        return false;
    SDL_SetWindowMinimumSize(m_window.get(), std::min(size.width, int(SMALLEST_SIZE.width * scale)),
        std::min(size.height, int(SMALLEST_SIZE.height * scale)));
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
    core::DiskFileSystem disk;
    if (const auto settings = common::readSettings(disk, settingsFile()))
        m_chosen_language = settings->language;
    if (!m_options.language.empty())
        m_chosen_language = m_options.language;
    m_texts.choose(language());
    logging::fact("Language of the window: " + m_texts.language());

    auto lock = common::DataLock::take();
    if (!lock)
        return std::unexpected(model::Error{lock.error().code, lock.error().message +
            (lock.error().code == model::ErrorCode::AccessDenied ? ". An AI program that has used it keeps it for two "
            "minutes after its last request" : "")});
    if (!createWindow())
        return std::unexpected(model::Error{model::ErrorCode::IoFailure, SDL_GetError()});
    auto graphics = gpu::Graphics::create(m_window.get(), m_options.graphics);
    if (!graphics)
        return std::unexpected(graphics.error());
    m_graphics = std::move(*graphics);
    noteScreens(m_window.get());
    auto ui = Ui::create(m_window.get(), m_graphics->renderer(), m_graphics->picture(gpu::PictureSide::Edited),
        m_graphics->picture(gpu::PictureSide::Before), m_graphics->picture(gpu::PictureSide::Map), m_graphics->thumbnails(),
        m_texts, *this);
    if (!ui)
        return std::unexpected(ui.error());
    m_ui = std::move(*ui);
    m_dialogs = Dialogs::create(m_ui->context(), m_graphics->thumbnails(), m_texts);
    if (!m_dialogs)
        return std::unexpected(model::Error{model::ErrorCode::IoFailure, "the folder \"ui\" is missing or damaged"});
    m_read_ahead = std::make_shared<ReadAhead>(common::openPhotoFiles(), std::make_shared<core::DiskFileSystem>(),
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
        std::error_code ignored;
        m_in_gallery = std::filesystem::is_directory(*m_options.path, ignored);
        open(*m_options.path);
    }
    else
        openLastFolder();
    refreshSize();
    SDL_AddEventWatch(watchResize, this);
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
        *m_editor, m_view, *m_crop, *m_spots, *m_curve, m_counts, m_map},
        PictureFlow::Callbacks{.on_ready = m_wake_up.signal(),
            .on_change = [this](DrawReason reason) { m_reasons.add(reason); },
            .on_shown = [this] { m_ui->show(content()); },
            .fail = [this](const model::Error & error) { fail(error); },
            .scale = [this] { return windowScale(); }});
    m_flow->addActions(m_actions);
    m_resting_photo = std::make_unique<RestingPhoto>(m_renderer);
    m_next_photo = std::make_unique<NextPhoto>(m_read_ahead, *m_workspace, *m_files, *m_gallery);
}

void Application::startCore(common::DataLock lock)
{
    m_program = std::make_unique<common::Program>(std::move(lock), m_renderer, m_wake_up.signal(),
        std::make_shared<core::GalleryHistory>(), m_options.places ? m_options.places : core::systemImportPlaces(),
        m_options.catalogue);
    m_workspace = &m_program->workspace();

    m_editor = std::make_unique<Editor>(*m_workspace, m_workspace->services().workers,
        [this] { m_reasons.add(DrawReason::Edit); });
    m_explorer = std::make_unique<Explorer>(*m_workspace, settingsFile(), m_texts,
        Explorer::Callbacks{.on_change = [this] { m_reasons.add(DrawReason::Gallery); },
            .on_folders = [this] {
                if (m_in_gallery && m_explorer->settings().folders_shown)
                    m_reasons.add(DrawReason::Gallery);
            },
            .show = [this](const std::filesystem::path & folder) { showFolder(folder); }});
    m_curve = std::make_unique<CurveTool>(*m_editor);
    m_picker = std::make_unique<PickerTool>([this](model::Point point) { pickWhiteBalance(point); });
    m_crop = std::make_unique<CropTool>(*m_editor);
    m_spots = std::make_unique<SpotTool>(*m_editor);
    m_photo_tools = {&m_no_tool, m_picker.get(), m_crop.get(), m_spots.get(), &m_map};
    core::DiskFileSystem disk;
    if (const auto settings = common::readSettings(disk, settingsFile()))
    {
        if (const auto background = findCurveBackground(settings->editor.curve_background))
            m_curve->setBackground(*background);
        if (const auto area = findCountedArea(settings->editor.histogram_area))
            m_counts.setArea(*area);
        m_map.turnOn(settings->editor.map_shown);
        if (settings->editor.folded)
            m_folded = *settings->editor.folded;
        m_section_order = settings->editor.section_order;
    }
    m_saved_settings = editorSettings();
    const auto jpegs = std::make_shared<rawio::JpegFiles>();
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
            .watch = m_explorer->watch()});
    m_photo_data = std::make_unique<PhotoData>(*m_workspace, [this] { m_reasons.add(DrawReason::Gallery); });
    m_explorer->attach(*m_gallery, m_ui->gallery(), m_ui->document());
    m_progress = std::make_unique<JobProgress>(*m_workspace, *m_dialogs, [this] { m_reasons.add(DrawReason::Gallery); });
    m_steps = std::make_unique<ChangeSteps>(*m_workspace, *m_progress,
        ChangeSteps::Callbacks{.on_change = [this] { m_reasons.add(DrawReason::Gallery); },
            .tell = [this](Message message) { m_editor->showNotice(std::move(message)); }});
    m_settings = std::make_unique<SettingsTasks>(*m_workspace, *m_dialogs, *m_steps,
        SettingsTasks::Callbacks{.on_change = [this] { m_reasons.add(DrawReason::Gallery); },
            .tell = [this](Message message) { m_editor->showNotice(std::move(message)); },
            .is_in_gallery = [this] { return m_in_gallery; }});
    m_presets = std::make_unique<PresetTasks>(*m_workspace, *m_dialogs, *m_settings, m_texts,
        PresetTasks::Callbacks{.on_change = [this] { m_reasons.add(DrawReason::Gallery); },
            .tell = [this](Message message) { m_editor->showNotice(std::move(message)); }});
    m_marks = std::make_unique<MarkTasks>(*m_workspace, *m_steps);
    m_filters = std::make_unique<FilterTasks>(*m_gallery, *m_dialogs, m_texts, [this](SortBy by) { sortBy(by); });
    m_sharpness = std::make_unique<SharpnessTasks>(*m_workspace, *m_gallery, [this] { m_reasons.add(DrawReason::Gallery); });
    m_idle_thumbnails = std::make_unique<IdleThumbnails>(*m_gallery);
    startFileTasks();
    startExportDialog();
    startRenameDialog();
    startImportDialog();
    startReports();
    m_screen_colours = std::make_unique<ScreenColourTasks>(m_window.get(), *m_graphics, *m_dialogs,
        ScreenColourTasks::Options{settingsFile(), m_options.screen_choice, m_options.read_screen,
            [this] { m_reasons.add(DrawReason::WindowState); }});
    addActions();
    if (!m_program->profileProblems().empty())
        m_editor->showNotice(simple("notice.profiles_unreadable"));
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

std::filesystem::path Application::settingsFile() const
{
    return m_options.settings_file.value_or(common::defaultSettingsFile());
}

common::EditorSettings Application::editorSettings() const
{
    return {.curve_background = std::string(nameOf(m_curve->background())), .folded = m_folded,
        .section_order = m_section_order, .histogram_area = std::string(nameOf(m_counts.area())), .map_shown = m_map.isOn()};
}

void Application::saveEditorSettings()
{
    const common::EditorSettings now = editorSettings();
    if (now == m_saved_settings)
        return;
    core::DiskFileSystem disk;
    const auto written = common::changeSettings(disk, settingsFile(), [&now](common::Settings & settings) {
        settings.editor = now;
        return model::Result<void>();
    });
    if (written)
        m_saved_settings = now;
    else
        logError("The settings were not saved", written.error());
}

std::string Application::language() const
{
    std::vector<std::string> codes{m_chosen_language};
    int count = 0;
    SDL_Locale ** locales = SDL_GetPreferredLocales(&count);
    for (int i = 0; i < count; ++i)
        codes.push_back(locales[i]->country ? std::format("{}-{}", locales[i]->language, locales[i]->country) :
            locales[i]->language);
    SDL_free(locales);
    return m_texts.bestOf(codes);
}

void Application::chooseLanguage(const std::string & code)
{
    if (code == m_chosen_language)
        return;
    m_chosen_language = code;
    m_language_is_outdated = true;
    m_reasons.add(DrawReason::Key);
    core::DiskFileSystem disk;
    const auto written = common::changeSettings(disk, settingsFile(), [&](common::Settings & settings) {
        settings.language = code;
        return model::Result<void>();
    });
    if (!written)
        logError("The settings were not saved", written.error());
}

void Application::changeLanguage()
{
    m_language_is_outdated = false;
    const std::string old = m_texts.language();
    const std::string wanted = language();
    if (wanted == old)
        return;
    m_texts.choose(wanted);
    m_label.dismiss();
    if (!m_ui->reload())
    {
        m_texts.choose(old);
        return;
    }
    m_explorer->moveTo(m_ui->document());
    m_dialogs->pullToFront();
    m_flow->showAgain();
}

bool Application::close()
{
    SDL_HideWindow(m_window.get());
    leaveCrop();
    m_editor->cancelChange();
    m_ui->leaveTextField();
    m_explorer->save();
    saveEditorSettings();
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
        .title = "PixelLight",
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
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "PixelLight",
            m_texts("notice.graphics_lost").c_str(), m_window.get());
}

bool Application::isPaused() const
{
    return !m_image_size && SDL_GetWindowFlags(m_window.get()) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED);
}

bool Application::isMoving() const
{
    return m_editor->isChanging() || m_view.isMoving() || isPanning();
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
        else if (m_reasons.any() || m_view.isMoving())
            wait = 0.0;
        else
        {
            ui_due = now() + m_ui->context().GetNextUpdateDelay() * 1000.0;
            wait = std::min(wait, ui_due - now());
        }
        wait = std::min(wait, m_label.due() - now());
        if (m_waiting_since)
            wait = std::max(wait, WAIT_STEP);
    }
    std::vector<std::optional<core::Time>> deadlines{m_workspace->nextDeadline(), m_gallery->nextDeadline(),
             m_explorer->nextDeadline(), m_photo_data->nextDeadline(), m_progress->nextDeadline(),
             m_import->nextDeadline(), m_idle_thumbnails->nextDeadline(), m_resting_photo->nextDeadline()};
    for (const PhotoTool * tool : m_photo_tools)
        deadlines.push_back(tool->nextDeadline());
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
    const SlowNote note("Bringing the window up to date");
    m_workspace->runPending();
    m_gallery->update();
    m_sharpness->update();
    m_explorer->update();
    m_progress->update();
    m_import->update();
    for (PhotoTool * tool : m_photo_tools)
        tool->update();
    updatePhotoData();
    m_idle_thumbnails->update(m_in_gallery && !isPaused() && !m_dialogs->isOpen() && m_workspace->jobs().isIdle());
    if (m_resting_photo->update(m_in_gallery && m_editor->document()))
        m_flow->loadAgain();
    if (paused || !m_running)
        return m_running;
    if (m_in_gallery && m_gallery->hasThumbnails())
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
    if (m_view.isMoving())
        m_reasons.add(DrawReason::Zoom);
    if (m_flow->hasNewPicture() || m_flow->hasSmallPictures())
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
    m_drives.run(path, [this, path, number, later = m_editor->later()] {
        std::error_code ignored;
        const bool is_folder = std::filesystem::is_directory(path, ignored);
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
    m_gallery->openFolder(folder, m_explorer->settings().with_subfolders);
}

void Application::showFolder(const std::filesystem::path & folder)
{
    if (!m_gallery->folder() || m_gallery->isFailed() || m_gallery->showsAll() ||
        m_gallery->hasSubfolders() != m_explorer->settings().with_subfolders || !isSamePath(*m_gallery->folder(), folder))
        openFolder(folder);
}

void Application::openLastFolder()
{
    const std::optional<std::filesystem::path> folder = m_explorer->settings().last_folder;
    if (!folder)
        return;
    const uint64_t number = ++m_path_number;
    m_drives.run(*folder, [this, folder = *folder, number, later = m_editor->later()] {
        std::error_code ignored;
        const bool is_there = std::filesystem::is_directory(folder, ignored);
        later([this, folder, number, is_there](Editor &) {
            if (number != m_path_number)
                return;
            m_paths_done = number;
            if (is_there)
                openFolder(folder);
        });
    });
}

void Application::updatePhotoData()
{
    const int photo = m_gallery->current();
    const bool is_wanted = m_in_gallery ? m_explorer->settings().info_shown : isOnlyShown();
    const bool is_shown = is_wanted && m_gallery->positionOf(photo) >= 0;
    m_photo_data->show(is_shown ? &m_gallery->photos()[size_t(photo)].stamp : nullptr);
    m_photo_data->update();
}

void Application::clickPhoto(int photo, PhotoClick click)
{
    if (m_gallery->positionOf(photo) < 0) // the cells still show the folder before
        return;
    switch (click)
    {
    case PhotoClick::Select: m_gallery->visit(photo); break;
    case PhotoClick::Open: openPhoto(photo); break;
    case PhotoClick::Toggle: m_gallery->toggle(photo); break;
    case PhotoClick::SelectTo: m_gallery->selectTo(photo, false); break;
    case PhotoClick::AddTo: m_gallery->selectTo(photo, true); break;
    }
}

void Application::clickStar(int photo, int star)
{
    if (m_gallery->positionOf(photo) < 0)
        return;
    const GalleryPhoto & clicked = m_gallery->photos()[size_t(photo)];
    const FileTasks::Photos photos = m_gallery->isSelected(photo) ? m_files->chosenPhotos() :
        FileTasks::Photos{{clicked.stamp.path}};
    markPhotos(photos, {.rating = star == clicked.mark.rating ? 0 : star});
}

void Application::clickStar(int star)
{
    if (m_in_gallery)
        return clickStar(m_gallery->current(), star);
    if (const core::Document * document = m_editor->document())
        markPhotos(m_files->currentPhoto(), {.rating = star == document->mark().rating ? 0 : star});
}

void Application::clickFilterStar(int star)
{
    m_filters->chooseRating(star);
}

void Application::openPhoto(int photo)
{
    const std::filesystem::path file = m_gallery->photos()[size_t(photo)].stamp.path;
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
    if (m_gallery->positionOf(m_gallery->current()) < 0)
        m_ui->gallery().move(*m_gallery, GridMove::First);
}

void Application::sortBy(SortBy by)
{
    if (by != m_gallery->sorting().by)
        m_gallery->sort({by, by != SortBy::Name});
    if (by == SortBy::Sharpness)
        m_sharpness->start();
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
    return scale > 0.0f ? scale : 1.0f;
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
    WindowContent content = describeWindow(m_texts, *m_editor, m_view, *m_gallery, m_folded, m_section_order);
    const SDL_WindowFlags flags = SDL_GetWindowFlags(m_window.get());
    content.badge = m_options.badge;
    describeCurve(content, m_texts, *m_curve);
    content.help = m_help;
    content.shows_before = m_flow->isUnedited();
    content.tool = m_tool;
    describeCrop(content, m_texts, *m_editor, *m_crop);
    if (m_editor->document())
        content.spot_count = m_texts.counted("spots.count", m_editor->shownState()->spots.size());
    if (const auto & counts = m_counts.current())
        describeClipping(content, m_texts, *counts);
    if (m_flow->isMissingFringes())
        showAsMissing(content.sections, model::ParamId::fringe_correction, m_texts("lens.not_measurable"));
    if (const core::Document * document = m_editor->document())
    {
        if (!document->info().lens.distortion)
            showAsMissing(content.sections, model::ParamId::distortion_correction, m_texts("lens.no_data"));
        if (!document->info().lens.vignetting)
            showAsMissing(content.sections, model::ParamId::vignetting_correction, m_texts("lens.no_data"));
    }
    splitSections(content);
    content.in_gallery = m_in_gallery;
    content.folders_shown = m_explorer->settings().folders_shown;
    content.with_subfolders = m_explorer->settings().with_subfolders;
    content.info_shown = m_explorer->settings().info_shown;
    if (m_in_gallery ? content.info_shown : content.is_jpeg)
        describePhotoData(content, m_texts, *m_gallery, *m_photo_data);
    m_files->describe(content);
    m_filters->describe(content);
    m_sharpness->describe(content, m_texts);
    content.import_place = m_import->foundPlace();
    content.import_tip = content.import_place.empty() ? m_texts("topbar.import_tip") :
        m_texts("topbar.import_from_tip", {{"name", content.import_place}});
    content.own_title_bar = m_own_title_bar;
    content.maximised = flags & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN);
    content.active = m_image_size || flags & SDL_WINDOW_INPUT_FOCUS;
    content.maximise_hovered = m_title_bar.isMaximiseHovered();
    content.maximise_pressed = m_title_bar.isMaximisePressed();
    content.actions = m_actions.states();
    return content;
}

void Application::prepare()
{
    const double start = now();
    m_view.animate(m_last_frame > 0.0 ? start - m_last_frame : 0.0);
    m_last_frame = start;
    m_frame_reasons = m_reasons.take();
    if (m_language_is_outdated)
        changeLanguage();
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
        m_ui->dropTypedText();
        setTool(Tool::None);
        m_dialogs->closeMenu();
        m_help.clear();
    }
    m_flow->updateBefore(m_in_gallery, m_tool);
    if (m_tool == Tool::Crop && !m_crop->isOpen()) // its photo was moved meanwhile
        setTool(Tool::None);
    m_explorer->prepare();
    m_dialogs->update();
    m_shown_save_state = m_editor->saveState();
    m_ui->show(content());
    m_ui->update();
    m_prepared = true;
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

bool SDLCALL Application::watchResize(void * self, SDL_Event * event)
{
    // Windows does not return to the main loop while a window is resized.
    Application & application = *static_cast<Application *>(self);
    if (event->type == SDL_EVENT_WINDOW_EXPOSED && event->window.data1 == 1 && !application.m_image_size)
    {
        application.refreshSize();
        application.m_reasons.add(DrawReason::WindowSize);
        application.drawNow();
    }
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
    m_idle_thumbnails->pause();
    m_screen_colours->handle(event);
    switch (event.type)
    {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED: m_running = false; break;
    case SDL_EVENT_KEY_DOWN: handleKey(event); break;
    case SDL_EVENT_KEY_UP:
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
            if (m_pick)
                photoTool().click(*m_pick);
            stopPointer();
        }
        [[fallthrough]];
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_WHEEL:
        if (event.type != SDL_EVENT_MOUSE_BUTTON_UP)
        {
            closePopups();
            hideLabel();
        }
        [[fallthrough]];
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP:
        RmlSDL::InputEventHandler(&m_ui->context(), m_window.get(), event);
        if (event.type == SDL_EVENT_WINDOW_MOUSE_LEAVE)
        {
            hideLabel();
            m_label.move(nullptr, now());
        }
        if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_RIGHT)
            openContextMenu(event.button);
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
    case SDL_EVENT_LOCALE_CHANGED:
        m_language_is_outdated = true;
        m_reasons.add(DrawReason::WindowState);
        break;
    case SDL_EVENT_WINDOW_EXPOSED: m_reasons.add(DrawReason::WindowExposed); break;
    case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
        m_title_bar.restorePlacement();
        m_reasons.add(DrawReason::WindowState);
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        stopPointer();
        hideLabel();
        finishKeys();
        m_dialogs->closeMenu();
        m_reasons.add(DrawReason::WindowState);
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        m_explorer->refreshDrives();
        m_import->refreshPlaces();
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
    if (m_dialogs->isOpen())
    {
        if (!m_dialogs->pressKey(event.key))
            RmlSDL::InputEventHandler(&m_ui->context(), m_window.get(), event);
        m_reasons.add(DrawReason::Key);
        return;
    }
    const std::optional<Action> action = actionFor(event.key);
    if (!action)
        RmlSDL::InputEventHandler(&m_ui->context(), m_window.get(), event);
    else if (!event.key.repeat || action->info().repeats)
        act(*action);
    m_reasons.add(DrawReason::Key);
}

std::optional<Action> Application::actionFor(const SDL_KeyboardEvent & event) const
{
    const KeyPress press{.key = specialKey(event.key),
        .control = (event.mod & SDL_KMOD_CTRL) != 0,
        .shift = (event.mod & SDL_KMOD_SHIFT) != 0,
        .alt = (event.mod & SDL_KMOD_ALT) != 0};
    const std::optional<Action> action = Action::find(press, m_in_gallery ? Scope::Gallery : Scope::Editor, m_ui->isTyping());
    if (!action)
        return action;
    const bool is_for_curve = *action == "previous" || *action == "next" || *action == "recycle";
    if ((is_for_curve && !m_in_gallery && m_ui->isOnCurve()) || (*action == "finish_crop" && m_tool != Tool::Crop) ||
        (press.key == KeyPress::Return && m_ui->isOnButton()))
        return std::nullopt;
    if (*action == "recycle" && m_tool == Tool::Spots)
        return Action("remove_spot");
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
        m_editor->moveSlider(m_ui->pointerOnSlider(pointer.x));
    const model::Point point = m_ui->canvasPoint(pointer.x, pointer.y);
    for (PhotoTool * tool : m_photo_tools)
        if (tool->isDragging())
            tool->move(point);
        else if (tool == &photoTool() && event.motion.state == 0)
            m_ui->showToolCursor(tool->cursorAt(point));
    if (m_flow->comparison().line().move(point.x))
        m_reasons.add(DrawReason::Pointer);
    if (m_pick && std::hypot(point.x - m_pick->x, point.y - m_pick->y) > CLICK_DISTANCE * windowScale())
        m_pick.reset();
    if (m_panning && !m_pick)
    {
        m_view.pan(point.x - m_panning->x, point.y - m_panning->y);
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
    m_curve->release();
    m_editor->releaseSlider();
    for (PhotoTool * tool : m_photo_tools)
        tool->release();
    m_flow->comparison().line().release();
    if (m_panning)
        m_reasons.add(DrawReason::Zoom);
    m_panning.reset();
    m_pick.reset();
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
    const bool changes_panel = tool == Tool::Crop || m_tool == Tool::Crop;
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

void Application::openManual()
{
    const std::filesystem::path folder = programFolder() / "manual";
    for (const std::string & language : {m_texts.language(), std::string(Texts::ENGLISH)})
        if (std::error_code ignored; std::filesystem::exists(folder / (language + ".html"), ignored) &&
            SDL_OpenURL(fileUrl(folder / (language + ".html")).c_str()))
            return;
    m_editor->showNotice(simple("notice.no_manual"));
}

void Application::addActions()
{
    using Behaviour = Actions::Behaviour;
    const auto has_photo = [this] { return m_editor->document() != nullptr; };
    m_actions.add("open_folder", {[this] { choosePath(true); }});
    m_actions.add("open_photo", {[this] { choosePath(false); }});
    m_actions.add("import", {[this] { importPhotos(); }});
    m_actions.add("export", {.run = [this] { exportPhotos(m_files->chosenPhotos()); },
        .is_enabled = [this, has_photo] { return m_in_gallery ? m_gallery->positionOf(m_gallery->current()) >= 0 : has_photo(); }});
    m_actions.add("show_gallery", {.run = [this] { showGallery(); }, .is_on = [this] { return m_in_gallery; }});
    m_actions.add("show_editor", {.run = [this] { showEditor(); }, .is_on = [this] { return !m_in_gallery; }});
    m_actions.add("undo", {.run = [this] { undo(); },
        .is_enabled = [this] { return m_crop->isOpen() ? m_crop->undoSetting().has_value() : m_editor->undoStep() != nullptr; }});
    m_actions.add("redo", {.run = [this] { redo(); },
        .is_enabled = [this] { return m_crop->isOpen() ? m_crop->redoSetting().has_value() : m_editor->redoStep() != nullptr; }});
    m_actions.add("show_history", {.run = [this] { showHistory(); }, .is_enabled = [this] { return canShowHistory(); }});
    m_actions.add("cancel", {[this] { cancel(); }});
    m_actions.add("dismiss_notice", {[this] { m_editor->dismissNotice(); }});
    m_actions.add("full_screen", {[this] { toggleFullScreen(); }});
    m_actions.add("open_manual", {[this] { openManual(); }});
    m_actions.add("problem_report", {[this] {
        if (finishEdits())
            m_report->ask();
    }});
    m_actions.add("minimise", {[this] { SDL_MinimizeWindow(m_window.get()); }});
    m_actions.add("maximise", {[this] { toggleMaximised(); }});
    m_actions.add("close", {[this] { m_running = false; }});

    m_actions.add("copy_settings", {[this] { changeSettings(SettingsAction::Copy, m_files->currentPhoto()); }});
    m_actions.add("paste_settings", {.run = [this] { changeSettings(SettingsAction::Paste, m_files->chosenPhotos()); },
        .is_enabled = [this] { return m_settings->canPaste(); }});
    m_actions.add("choose_settings", {[this] { changeSettings(SettingsAction::Choose, m_files->chosenPhotos()); }});
    const auto mark = [this](core::MarkPatch patch) {
        return Behaviour{[this, patch] { markPhotos(m_files->chosenPhotos(), patch); }};
    };
    m_actions.add("rate_0", mark({.rating = 0}));
    m_actions.add("rate_1", mark({.rating = 1}));
    m_actions.add("rate_2", mark({.rating = 2}));
    m_actions.add("rate_3", mark({.rating = 3}));
    m_actions.add("rate_4", mark({.rating = 4}));
    m_actions.add("rate_5", mark({.rating = 5}));
    m_actions.add("pick", mark({.flag = core::Flag::Picked}));
    m_actions.add("reject", mark({.flag = core::Flag::Rejected}));
    m_actions.add("unflag", mark({.flag = core::Flag::None}));
    const auto toggle = [this, has_photo](core::Flag flag) {
        return Behaviour{.run = [this, flag] { toggleFlag(flag); },
            .is_on = [this, flag] { return shownFlag() == flag; },
            .is_enabled = [this, has_photo] { return has_photo() && m_editor->saveState() != SaveState::ViewOnly; }};
    };
    m_actions.add("toggle_pick", toggle(core::Flag::Picked));
    m_actions.add("toggle_reject", toggle(core::Flag::Rejected));

    m_actions.add("search", {[this] {
        showGallery();
        prepare();
        m_ui->focusSearch();
    }});
    m_actions.add("clear_search", {[this] {
        search({});
        m_filters->clear();
    }});
    m_actions.add("reverse_order", {[this] { m_gallery->sort({m_gallery->sorting().by, !m_gallery->sorting().descending}); }});
    m_actions.add("open_selected", {[this] {
        if (!m_explorer->openRow() && m_gallery->positionOf(m_gallery->current()) >= 0)
            openPhoto(m_gallery->current());
    }});
    const auto go = [this](GridMove direction) {
        return Behaviour{[this, direction] {
            if (!m_explorer->move(direction))
                m_ui->gallery().move(*m_gallery, direction);
        }};
    };
    m_actions.add("go_left", go(GridMove::Left));
    m_actions.add("go_right", go(GridMove::Right));
    m_actions.add("go_up", go(GridMove::Up));
    m_actions.add("go_down", go(GridMove::Down));
    m_actions.add("go_page_up", go(GridMove::PageUp));
    m_actions.add("go_page_down", go(GridMove::PageDown));
    m_actions.add("go_first", go(GridMove::First));
    m_actions.add("go_last", go(GridMove::Last));
    const auto select = [this](GridMove direction) {
        return Behaviour{[this, direction] { m_ui->gallery().move(*m_gallery, direction, true); }};
    };
    m_actions.add("select_left", select(GridMove::Left));
    m_actions.add("select_right", select(GridMove::Right));
    m_actions.add("select_up", select(GridMove::Up));
    m_actions.add("select_down", select(GridMove::Down));
    m_actions.add("select_page_up", select(GridMove::PageUp));
    m_actions.add("select_page_down", select(GridMove::PageDown));
    m_actions.add("select_first", select(GridMove::First));
    m_actions.add("select_last", select(GridMove::Last));
    m_actions.add("select_all", {[this] { m_gallery->selectAll(); }});
    m_actions.add("clear_selection", {[this] { m_gallery->select(m_gallery->current()); }});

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
        },
        .is_on = [this] { return m_spots->showsCircles(); }});
    m_actions.add("remove_spot", {.run = [this] { m_spots->removeSelected(); },
        .is_enabled = [this] { return m_spots->selected().has_value(); }});
    m_actions.add("swap_crop_sides", {.run = [this] { m_crop->swapSides(); },
        .is_enabled = [this] { return m_crop->isOpen() && m_crop->ratio() != CropRatio::Square; }});
    m_actions.add("reset_crop", {.run = [this] { m_crop->reset(); }, .is_enabled = [this] { return m_crop->canReset(); }});
    m_actions.add("cancel_crop", {[this] { setTool(Tool::None, false); }});
    m_actions.add("finish_crop", {[this] { leaveCrop(); }});

    m_explorer->addActions(m_actions);
    m_filters->addActions(m_actions);
    m_sharpness->addActions(m_actions);
    m_files->addActions(m_actions);
    m_actions.add("menu", {[this] { openMenuByKey(); }});
    m_screen_colours->addActions(m_actions);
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

void Application::cancel()
{
    if (m_in_gallery && m_explorer->leave())
        return;
    if (std::ranges::any_of(m_photo_tools, &PhotoTool::cancelDrag))
        return;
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
        setTool(Tool::None, false);
    else if (!m_in_gallery && m_tool != Tool::Crop && m_curve->selected())
        m_curve->deselect();
    else if (m_in_gallery && !m_ui->isTyping() && m_gallery->selectedCount() > 1)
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
    else
        m_editor->dismissNotice();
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

void Application::choosePath(bool folder)
{
    using Later = std::function<void(std::function<void(Editor &)>)>;
    struct Answer
    {
        Application * application;
        Later later;
        std::shared_ptr<std::atomic<bool>> open;
        std::string photos;
        std::string all_files;
        std::string extensions = openedExtensions();
        std::array<SDL_DialogFileFilter, 2> filters{};
    };
    if (m_dialog_open->exchange(true))
        return;
    const auto answered = [](void * data, const char * const * files, int) {
        const std::unique_ptr<Answer> answer(static_cast<Answer *>(data));
        answer->open->store(false);
        if (!files)
            answer->later([error = std::string(SDL_GetError())](Editor & editor) {
                logging::warning("The dialog for files did not open: {}", error);
                editor.showNotice(simple("notice.no_file_dialog"));
            });
        else if (*files)
            answer->later([application = answer->application, path = fromUtf8(*files)](Editor &) {
                application->open(path);
            });
    };
    const std::string start = m_gallery->folder() ? core::toUtf8(*m_gallery->folder()) : std::string();
    const char * const location = start.empty() ? nullptr : start.c_str();
    const auto answer = new Answer{this, m_editor->later(), m_dialog_open, m_texts("dialog.photos"),
        m_texts("dialog.all_files")};
    answer->filters = {{{answer->photos.c_str(), answer->extensions.c_str()}, {answer->all_files.c_str(), "*"}}};
    if (folder)
        SDL_ShowOpenFolderDialog(answered, answer, m_window.get(), location, false);
    else
        SDL_ShowOpenFileDialog(answered, answer, m_window.get(), answer->filters.data(),
            int(answer->filters.size()), location, false);
}

void Application::startFileTasks()
{
    m_files = std::make_unique<FileTasks>(*m_workspace, *m_ui, *m_dialogs, *m_progress, *m_steps, *m_gallery, *m_explorer,
        *m_editor, FileTasks::Callbacks{.on_change = [this] { m_reasons.add(DrawReason::Gallery); },
            .choose_folder = [this](const auto & start, auto chosen) { askFolder(start, std::move(chosen)); },
            .open_photo = [this](int photo) { openPhoto(photo); },
            .show_gallery = [this] { showGallery(); },
            .show_folder = [this](const std::filesystem::path & folder) { openFolder(folder); },
            .is_in_gallery = [this] { return m_in_gallery; },
            .export_photos = [this](const FileTasks::Photos & photos) { exportPhotos(photos); },
            .rename_photos = [this](std::vector<core::PhotoToName> photos) { m_rename->ask(std::move(photos)); },
            .change_settings = [this](SettingsAction action, const FileTasks::Photos & photos) {
                changeSettings(action, photos);
            },
            .can_paste = [this] { return m_settings->canPaste(); },
            .show_presets = [this](model::Point place) {
                if (finishEdits())
                    m_presets->showMenu(place, m_files->chosenPhotos(), m_files->currentPhoto());
            },
            .mark_photos = [this](const FileTasks::Photos & photos, const core::MarkPatch & patch) {
                markPhotos(photos, patch);
            },
            .leave_crop = [this] { leaveCrop(); }});
}

void Application::startExportDialog()
{
    core::DiskFileSystem disk;
    const auto settings = common::readSettings(disk, settingsFile());
    m_export = std::make_unique<ExportDialog>(*m_workspace, *m_dialogs, *m_progress,
        settings ? settings->exporting : common::ExportSettings(),
        ExportDialog::Callbacks{.on_change = [this] { m_reasons.add(DrawReason::Edit); },
            .tell = [this](Message message) { m_editor->showNotice(std::move(message)); },
            .choose_folder = [this](const auto & start, auto chosen) { askFolder(start, std::move(chosen)); },
            .show_file = [this](const std::filesystem::path & file) { m_files->showInExplorer(file, false); },
            .save = [this](const common::ExportSettings & now) {
                core::DiskFileSystem disk;
                const auto written = common::changeSettings(disk, settingsFile(), [&now](common::Settings & settings) {
                    settings.exporting = now;
                    return model::Result<void>();
                });
                if (!written)
                    logError("The settings were not saved", written.error());
            }});
}

void Application::startRenameDialog()
{
    core::DiskFileSystem disk;
    const auto settings = common::readSettings(disk, settingsFile());
    m_rename = std::make_unique<RenameDialog>(*m_workspace, *m_dialogs, *m_steps,
        settings ? settings->renaming : common::RenameSettings(),
        RenameDialog::Callbacks{.on_change = [this] { m_reasons.add(DrawReason::Edit); },
            .tell = [this](Message message) { m_editor->showNotice(std::move(message)); },
            .save = [this](const common::RenameSettings & now) {
                core::DiskFileSystem disk;
                const auto written = common::changeSettings(disk, settingsFile(), [&now](common::Settings & settings) {
                    settings.renaming = now;
                    return model::Result<void>();
                });
                if (!written)
                    logError("The settings were not saved", written.error());
            }});
}

void Application::startImportDialog()
{
    core::DiskFileSystem disk;
    const auto settings = common::readSettings(disk, settingsFile());
    m_import = std::make_unique<ImportDialog>(*m_workspace, *m_dialogs, *m_progress,
        settings ? settings->importing : common::ImportSettings(),
        ImportDialog::Callbacks{.on_change = [this] { m_reasons.add(DrawReason::Gallery); },
            .choose_folder = [this](const auto & start, auto chosen) { askFolder(start, std::move(chosen)); },
            .show_photos = [this](const core::Job & job, const std::filesystem::path & root) {
                const bool with_subfolders = m_explorer->settings().with_subfolders;
                const auto photos = importedPhotos(job, root, with_subfolders);
                if (!photos)
                    return;
                m_paths_done = ++m_path_number;
                showGallery();
                m_gallery->showPhotos(photos->folder, with_subfolders, photos->photos);
            },
            .save = [this](const common::ImportSettings & now) {
                core::DiskFileSystem disk;
                const auto written = common::changeSettings(disk, settingsFile(), [&now](common::Settings & settings) {
                    settings.importing = now;
                    return model::Result<void>();
                });
                if (!written)
                    logError("The settings were not saved", written.error());
            },
            .prepare = prepared});
}

void Application::startReports()
{
    m_report = std::make_unique<ReportTasks>(*m_workspace, *m_dialogs, ReportTasks::Options{.settings_file = settingsFile(),
        .folder = m_options.report_folder.value_or(common::desktopFolder()),
        .on_change = [this] { m_reasons.add(DrawReason::WindowState); },
        .show_file = [this](const std::filesystem::path & file) {
            if (!m_options.report_folder)
                m_files->showInExplorer(file, false);
        },
        .photo = [this]() -> std::optional<model::PhotoId> {
            const FileTasks::Photos photos = m_files->currentPhoto();
            return photos.empty() ? std::nullopt : std::optional(photos.front());
        }});
}

void Application::importPhotos()
{
    if (finishEdits())
        m_import->ask();
}

void Application::askFolder(const std::filesystem::path & start, std::function<void(std::filesystem::path)> chosen)
{
    chooseFolder(m_window.get(), start, m_dialog_open, [later = m_editor->later(), chosen](const auto & answer) {
        later([answer, chosen](Editor & editor) {
            if (!answer)
                editor.showNotice(simple("notice.no_file_dialog"));
            else if (*answer)
                chosen(**answer);
        });
    });
}

bool Application::finishEdits()
{
    leaveControls();
    leaveCrop();
    return !m_editor->isChanging();
}

void Application::exportPhotos(const FileTasks::Photos & photos)
{
    if (finishEdits())
        m_export->ask(photos);
}

void Application::changeSettings(SettingsAction action, const FileTasks::Photos & photos)
{
    if (finishEdits())
        m_settings->run(action, photos);
}

void Application::markPhotos(const FileTasks::Photos & photos, const core::MarkPatch & patch)
{
    if (!m_editor->isChanging())
        m_marks->set(photos, patch);
}

void Application::toggleFlag(core::Flag flag)
{
    markPhotos(m_files->chosenPhotos(), {.flag = shownFlag() == flag ? core::Flag::None : flag});
}

core::Flag Application::shownFlag() const
{
    if (m_in_gallery)
        return m_gallery->positionOf(m_gallery->current()) < 0 ? core::Flag::None :
            m_gallery->photos()[size_t(m_gallery->current())].mark.flag;
    return m_editor->document() ? m_editor->document()->mark().flag : core::Flag::None;
}

void Application::openContextMenu(const SDL_MouseButtonEvent & event)
{
    if (m_dialogs->isOpen())
        return;
    const float density = SDL_GetWindowPixelDensity(m_window.get());
    const model::Point point{event.x * density, event.y * density};
    Rml::Element * element = m_ui->context().GetElementAtPoint({point.x, point.y});
    if (!showSectionMenu(element, point))
        m_files->openMenu(element, point);
}

void Application::openMenuByKey()
{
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
    std::vector<MenuItem> items = sectionMenu(m_texts, standardOrder(), m_section_order, m_ui->sectionOfTitle(element),
        [this](SectionOrder order) { m_section_order = std::move(order); });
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
    m_actions.run(action);
}

void Application::pressSlider(const std::string & param, float pointer, float half_thumb)
{
    if (const auto id = idOf(param))
        m_editor->pressSlider(*id, pointer, half_thumb);
}

void Application::resetControl(const std::string & param)
{
    if (const auto id = idOf(param))
        m_editor->reset(*id);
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
    if (std::erase(m_folded, id) == 0)
        m_folded.push_back(id);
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

void Application::closePopups()
{
    if (!m_ui->isInHelp())
        m_help.clear();
}

void Application::hideLabel()
{
    m_label.dismiss();
    m_ui->hideLabel();
}

void Application::openList(const std::string & name, Rml::Element & button)
{
    m_help.clear();
    if (name == PRESET_LIST)
    {
        if (finishEdits())
            m_presets->showList(button, m_files->chosenPhotos(), m_files->currentPhoto());
        return;
    }
    std::vector<MenuItem> items;
    if (name == LANGUAGE_LIST)
    {
        const auto add = [&](const std::string & code, const std::string & label) {
            items.push_back({.label = label, .action = [this, code] { chooseLanguage(code); },
                .is_chosen = code == m_chosen_language});
        };
        add("", m_texts("language.system"));
        for (const Language & language : m_texts.languages())
            add(language.code, language.name);
    }
    else if (name == HELP_LIST)
        items = {{.label = m_texts("help.manual"), .action = [this] { act("open_manual"); }, .keys = "F1"},
            {.label = m_texts("help.report"), .action = [this] { act("problem_report"); }}};
    else if (const core::ParamInfo * info = core::findParam(name))
    {
        const Control control = describeControl(m_texts, *info, m_editor->document(), m_editor->shownState().get());
        for (const ControlChoice & choice : control.choices)
            items.push_back({.label = choice.label, .action = [this, name, choice] { choose(name, choice.name); },
                .keys = choice.note, .is_chosen = choice.chosen, .is_enabled = !choice.missing});
    }
    else
        items = m_filters->itemsOf(name, button);
    if (!items.empty())
        m_dialogs->showList(button, std::move(items));
}

void Application::enterText(const std::string & param, const std::string & text)
{
    const core::ParamInfo * info = core::findParam(param);
    if (!info)
        return;
    const std::optional<float> value = parseNumber(*info, text);
    const core::NumberRange * range = rangeOf(*info);
    if (!value)
        m_editor->showNotice(notANumber(text));
    else if (range && (*value < range->min || *value > range->max))
        m_editor->showNotice(outOfRange(*info));
    else
    {
        m_editor->set(info->id, *value);
        m_crop->remember();
    }
}

void Application::stepByKey(const std::string & param, int direction)
{
    if (const auto id = idOf(param))
        m_editor->stepByKey(*id, direction);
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
    if ((m_tool != Tool::Crop && m_map.press(point)) || photoTool().press(point))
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

SDL_Window * Application::window() const
{
    return m_window.get();
}

Ui & Application::ui()
{
    return *m_ui;
}

const Texts & Application::texts() const
{
    return m_texts;
}

Editor & Application::editor()
{
    return *m_editor;
}

CurveTool & Application::curve()
{
    return *m_curve;
}

CropTool & Application::crop()
{
    return *m_crop;
}

SpotTool & Application::spots()
{
    return *m_spots;
}

const Comparison & Application::comparison() const
{
    return m_flow->comparison();
}

Gallery & Application::gallery()
{
    return *m_gallery;
}

Explorer & Application::explorer()
{
    return *m_explorer;
}

FileTasks & Application::files()
{
    return *m_files;
}

ImportDialog & Application::importing()
{
    return *m_import;
}

ExportDialog & Application::exporting()
{
    return *m_export;
}

core::Workspace & Application::workspace()
{
    return *m_workspace;
}

Dialogs & Application::dialogs()
{
    return *m_dialogs;
}

Tool Application::tool() const
{
    return m_tool;
}

bool Application::isInGallery() const
{
    return m_in_gallery;
}

const View & Application::view() const
{
    return m_view;
}

gpu::Graphics & Application::graphics()
{
    return *m_graphics;
}

const Actions & Application::actions() const
{
    return m_actions;
}

const DrawReasons & Application::reasons() const
{
    return m_reasons;
}

int Application::framesDrawn() const
{
    return m_frames;
}

uint64_t Application::shownPicture() const
{
    return m_flow->shownPicture();
}

uint64_t Application::requestedPicture() const
{
    return m_flow->requestedPicture();
}

double Application::firstFrameTime() const
{
    return m_first_frame;
}

double Application::firstPictureTime() const
{
    return m_flow->firstPictureTime();
}
}
