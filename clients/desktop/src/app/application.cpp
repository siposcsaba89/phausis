#include "app/application.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <format>
#include <limits>
#include <core/file_system.h>
#include <model/geometry.h>
#include <rawio/jpeg_files.h>
#include <render/image_version.h>
#include "app/folder_dialog.h"
#include "app/resources.h"
#include "logic/messages.h"
#include "system/system.h"

namespace desktop
{
namespace
{
constexpr model::Size WANTED_SIZE{1600, 900};
constexpr model::Size SMALLEST_SIZE{820, 520};
/// A picture that is ready within this time appears in the same frame as the control that changed it.
constexpr double HOLD_TIME = 8.0;
constexpr double LONGEST_WAIT = 500.0; /// milliseconds
constexpr double WAIT_STEP = 5.0;
constexpr float WHEEL_ZOOM = 1.25f;
constexpr float PICK_RADIUS = 5.0f; /// dp
constexpr float CLICK_DISTANCE = 4.0f; /// dp; a longer way moves the photo
constexpr float CROP_MARGIN = 14.0f; /// dp around the photo, for the handles
constexpr float CROP_REACH = 12.0f; /// dp
constexpr float LINE_MARGIN = 17.0f; /// dp; the handle of the comparison stays on the photo
constexpr double NEVER = std::numeric_limits<double>::infinity();

double now()
{
    return double(SDL_GetTicksNS()) * 1e-6;
}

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

bool canRepeat(KeyCommand command)
{
    return command == KeyCommand::Undo || command == KeyCommand::Redo ||
        (command >= KeyCommand::Left && command <= KeyCommand::PageDown) ||
        (command >= KeyCommand::SelectLeft && command <= KeyCommand::SelectPageDown);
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
    m_import.reset();
    m_rename.reset();
    m_export.reset();
    m_files.reset();
    m_marks.reset();
    m_filters.reset();
    m_sharpness.reset();
    m_presets.reset();
    m_settings.reset();
    m_steps.reset();
    m_progress.reset();
    m_dialogs.reset();
    m_comparison.reset();
    m_jpegs.reset();
    m_pictures.reset();
    m_explorer.reset();
    m_tones.reset();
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
    auto ui = Ui::create(m_window.get(), m_graphics->renderer(), m_graphics->picture(gpu::PictureSide::Edited),
        m_graphics->picture(gpu::PictureSide::Before), m_graphics->thumbnails(), m_texts, *this);
    if (!ui)
        return std::unexpected(ui.error());
    m_ui = std::move(*ui);
    m_dialogs = Dialogs::create(m_ui->context(), m_graphics->thumbnails(), m_texts);
    if (!m_dialogs)
        return std::unexpected(model::Error{model::ErrorCode::IoFailure, "the folder \"ui\" is missing or damaged"});
    m_renderer = m_create_renderer(*m_graphics);
    startCore(std::move(*lock));
    m_pictures = std::make_unique<PictureSource>(m_renderer, m_wake_up.signal());
    m_comparison = std::make_unique<Comparison>(m_renderer, *m_pictures, m_wake_up.signal());
    m_jpegs = std::make_unique<JpegPictures>(m_graphics->device(), m_workspace->services().source, m_pictures->answers());
    m_tones = std::make_unique<ToneSource>(m_renderer, m_wake_up.signal());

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
    drawNow();
    if (!m_options.hidden)
        SDL_ShowWindow(m_window.get());
    return {};
}

void Application::startCore(common::DataLock lock)
{
    m_program = std::make_unique<common::Program>(std::move(lock), m_renderer, m_wake_up.signal(),
        std::make_shared<core::GalleryHistory>(), m_options.places ? m_options.places : core::systemImportPlaces(),
        m_options.catalogue);
    m_workspace = &m_program->workspace();
    for (const std::string & problem : m_program->profileProblems())
        std::fprintf(stderr, "%s\n", problem.c_str());

    m_editor = std::make_unique<Editor>(*m_workspace, m_workspace->services().workers,
        [this] { m_reasons.add(DrawReason::Edit); });
    m_explorer = std::make_unique<Explorer>(*m_workspace, settingsFile(), m_texts,
        Explorer::Callbacks{.on_change = [this] { m_reasons.add(DrawReason::Gallery); },
            .show = [this](const std::filesystem::path & folder) { showFolder(folder); }});
    m_curve = std::make_unique<CurveTool>(*m_editor);
    m_crop = std::make_unique<CropTool>(*m_editor);
    m_spots = std::make_unique<SpotTool>(*m_editor);
    core::DiskFileSystem disk;
    if (const auto settings = common::readSettings(disk, settingsFile()))
    {
        if (const auto background = findCurveBackground(settings->editor.curve_background))
            m_curve->setBackground(*background);
        m_folded = settings->editor.folded;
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
            {.report = [](const std::string & problem) { std::fprintf(stderr, "%s\n", problem.c_str()); }}),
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
    startFileTasks();
    startExportDialog();
    startRenameDialog();
    startImportDialog();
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
    return {.curve_background = std::string(nameOf(m_curve->background())), .folded = m_folded};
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
        std::fprintf(stderr, "%s\n", written.error().message.c_str());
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
        std::fprintf(stderr, "%s\n", written.error().message.c_str());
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
    m_ui->showHistogram(m_statistics.transform(shapeOf));
    showTones();
    placePicture();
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
    std::fprintf(stderr, "%s\n", error.message.c_str());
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
    return m_editor->isChanging() || m_view.isMoving() || m_panning;
}

bool Application::isSettled() const
{
    if (!m_editor->opening().empty() || m_paths_done != m_path_number || isMoving() || m_reasons.any() || m_prepared ||
        m_pictures->hasPicture() || m_late_picture || m_pair_is_outdated || !m_gallery->isIdle() || !m_steps->isIdle())
        return false;
    if (m_in_gallery)
        return m_photo_data->isIdle() && m_ui->gallery().missing(*m_gallery) == 0 && m_ui->context().GetNextUpdateDelay() > 0.1;
    return m_shown.number == m_requests.last() && !m_tones->isBusy() && !(m_comparison->isOn() && m_comparison->isBusy()) &&
        m_shown.photo_number == m_editor->photoNumber() && m_ui->context().GetNextUpdateDelay() > 0.1;
}

bool Application::step(std::chrono::duration<double, std::milli> longest_wait)
{
    const bool paused = isPaused();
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
    for (const std::optional<core::Time> & deadline : {m_workspace->nextDeadline(), m_gallery->nextDeadline(),
             m_explorer->nextDeadline(), m_photo_data->nextDeadline(), m_progress->nextDeadline(),
             m_import->nextDeadline(), m_spots->nextDeadline()})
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
    m_workspace->runPending();
    m_gallery->update();
    m_sharpness->update();
    m_explorer->update();
    m_progress->update();
    m_import->update();
    m_spots->update();
    updatePhotoData();
    if (paused || !m_running)
        return m_running;
    if (m_in_gallery && m_gallery->hasThumbnails())
        m_reasons.add(DrawReason::Thumbnails);

    if (now() >= ui_due - 1.0)
        m_reasons.add(DrawReason::UiTimer);
    if (m_label.takeDue(now()))
    {
        m_ui->showLabel();
        m_reasons.add(DrawReason::UiTimer);
    }
    if (m_view.isMoving())
        m_reasons.add(DrawReason::Zoom);
    if (hasNewPicture() || m_tones->hasTones())
        m_reasons.add(DrawReason::Picture);
    if (isWaitingForPhoto())
        return m_running;
    if (!m_prepared && m_reasons.any())
        prepare();
    if (m_prepared && (hasNewPicture() || now() >= m_hold_until))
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
        openPhoto(*photo);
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
    stopComparison();
    m_before.reset();
    m_kept.reset();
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
    WindowContent content = describeWindow(m_texts, *m_editor, m_view, *m_gallery, m_folded);
    const SDL_WindowFlags flags = SDL_GetWindowFlags(m_window.get());
    content.badge = m_options.badge;
    describeCurve(content, m_texts, *m_curve);
    content.help = m_help;
    content.marks_clipping = m_marks_clipping;
    content.shows_before = m_before.has_value();
    content.compares = m_comparison->isOn();
    const std::shared_ptr<const model::EditState> before = stateBefore();
    content.can_show_before = before && *before != *m_editor->shownState();
    content.tool = m_tool;
    describeCrop(content, m_texts, *m_editor, *m_crop);
    describeSpots(content, m_texts, *m_editor, *m_spots);
    if (m_statistics)
        describeClipping(content, m_texts, *m_statistics);
    if (m_fringes_missing)
        showAsMissing(content.sections, model::ParamId::fringe_correction, m_texts("lens.not_measurable"));
    if (const core::Document * document = m_editor->document())
    {
        if (!document->info().lens.distortion)
            showAsMissing(content.sections, model::ParamId::distortion_correction, m_texts("lens.no_data"));
        if (!document->info().lens.vignetting)
            showAsMissing(content.sections, model::ParamId::vignetting_correction, m_texts("lens.no_data"));
    }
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
    content.can_paste = m_settings->canPaste();
    content.own_title_bar = m_own_title_bar;
    content.maximised = flags & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN);
    content.active = m_image_size || flags & SDL_WINDOW_INPUT_FOCUS;
    content.maximise_hovered = m_title_bar.isMaximiseHovered();
    content.maximise_pressed = m_title_bar.isMaximisePressed();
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
        stopComparison();
        m_before.reset();
        m_kept.reset();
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
        m_ui->placePicture({});
        m_dialogs->closeMenu();
        m_statistics.reset();
        m_fringes_missing = false;
        m_ui->showHistogram(std::nullopt);
        m_help.clear();
        m_curve_inputs.reset();
        showTones();
    }
    updateBefore();
    if (m_tool == Tool::Crop && !m_crop->isOpen()) // its photo was moved meanwhile
        setTool(Tool::None);
    m_explorer->prepare();
    m_dialogs->update();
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
    requestPicture();
    requestTones();
}

void Application::requestPicture()
{
    m_hold_until = 0.0;
    const core::Document * document = m_editor->document();
    if (!document || m_view.canvas().width <= 0 || m_view.canvas().height <= 0)
        return;
    if (document->isOnlyShown())
        return requestJpeg(*document);
    std::shared_ptr<const model::EditState> state = pictureState();
    m_image_geometry = model::geometryOf(document->info(), *state);
    m_crop_view.reset();
    if (m_tool == Tool::Crop)
    {
        m_crop->setCanvas(m_view.canvas(), CROP_MARGIN * windowScale(), CROP_REACH * windowScale());
        m_crop_view = m_crop->view();
        m_ui->showCrop(m_crop->frame(), m_crop->isDragging() || m_editor->isChanging());
        model::EditState whole = *state;
        whole.framing = wholePhoto(m_image_geometry).framing;
        state = std::make_shared<const model::EditState>(std::move(whole));
        if (!m_editor->isChanging() || m_crop_picture == model::Size())
            m_crop_picture = m_crop->pictureSize();
    }
    else
        m_view.setPhotoSize(document->imageSize(*state));
    m_spots->setCanvas(m_view.place({}), CROP_REACH * windowScale());
    m_ui->showSpots(m_tool == Tool::Spots ? m_spots->marks() : std::vector<SpotMark>());
    model::RenderRequest request = document->renderRequest(state);
    request.region = m_crop_view ? model::Rect() : m_view.region();
    request.output_size = pictureSize(m_crop_view ? m_crop_picture : m_view.size(), m_pictures->copies(), isMoving());
    const bool toggled = std::exchange(m_before_toggled, false);
    if (m_comparison->isOn())
        return requestPair(*document, std::move(request));
    const std::optional<uint64_t> number = m_requests.next(m_editor->photoNumber(), request);
    if (!number)
        return;
    request.may_be_unfinished = true;
    m_asked = {*number, m_editor->photoNumber(), model::geometryOf(document->info(), *state), std::move(request)};
    m_hold_until = now() + HOLD_TIME;
    if (m_kept && asksForSame(m_kept->render, m_asked.render))
    {
        m_kept->number = *number;
        m_pictures->reuse(std::move(*std::exchange(m_kept, m_on_screen)));
        return;
    }
    if (toggled)
        m_kept = m_on_screen;
    else if (m_kept && (m_kept->render.region != m_asked.render.region ||
        m_kept->render.output_size != m_asked.render.output_size))
        m_kept.reset();
    m_pictures->request(m_asked);
}

void Application::requestPair(const core::Document & document, model::RenderRequest edited)
{
    m_comparison->collect();
    if (m_comparison->isWaiting())
    {
        m_pair_is_outdated = true;
        return;
    }
    m_pair_is_outdated = false;
    model::RenderRequest before = document.renderRequest(stateBefore());
    before.region = edited.region;
    before.output_size = pictureSize(m_view.size(), m_pictures->copies(), m_view.isMoving() || m_panning);
    m_comparison->prepare(edited, before);
    const auto ask = [&](gpu::PictureSide side, PictureRequests & requests, model::RenderRequest request) {
        const std::optional<uint64_t> number = requests.next(m_editor->photoNumber(), request);
        if (!number)
            return;
        request.may_be_unfinished = true;
        PictureRequest asked{*number, m_editor->photoNumber(), m_image_geometry, std::move(request)};
        if (side == gpu::PictureSide::Edited)
            m_asked = asked;
        m_hold_until = now() + HOLD_TIME;
        for (const auto & known : {m_on_screen, m_kept})
            if (known && known->photo_number == asked.photo_number && asksForSame(known->render, asked.render))
            {
                FinishedPicture picture = *known;
                picture.number = *number;
                return m_comparison->put(side, std::move(picture));
            }
        m_comparison->request(side, std::move(asked));
    };
    ask(gpu::PictureSide::Edited, m_requests, std::move(edited));
    ask(gpu::PictureSide::Before, m_comparison->requestsBefore(), std::move(before));
    m_on_screen.reset();
    m_kept.reset();
}

void Application::requestJpeg(const core::Document & document)
{
    m_image_geometry = document.geometry();
    m_crop_view.reset();
    model::RenderRequest request = document.renderRequest(document.state());
    request.output_size = document.imageSize();
    const std::optional<uint64_t> number = m_requests.next(m_editor->photoNumber(), request);
    if (!number)
        return;
    request.output_size = m_view.size();
    request.may_be_unfinished = true;
    m_asked = {*number, m_editor->photoNumber(), document.geometry(), std::move(request)};
    m_hold_until = now() + HOLD_TIME;
    m_jpegs->request(m_asked, document.photo(), document.info());
}

void Application::requestTones()
{
    const core::Document * document = m_editor->document();
    if (!document || document->isOnlyShown() || m_view.isMoving() || m_panning || !showsBefore(m_curve->background()) ||
        !m_ui->isCurveVisible())
        return;
    model::RenderRequest request = document->renderRequest(pictureState());
    request.region = m_view.region();
    request.output_size = m_view.size();
    m_tones->request(m_editor->photoNumber(), std::move(request));
}

void Application::takeTones()
{
    if (const auto tones = m_tones->take(); tones && tones->photo_number == m_editor->photoNumber())
    {
        m_curve_inputs = tones->line;
        showTones();
    }
}

void Application::showTones()
{
    const CurveBackground background = m_curve->background();
    std::optional<HistogramLine> after;
    if (showsAfter(background) && m_statistics)
        after = lineOf(*m_statistics);
    m_ui->showTones(showsBefore(background) ? m_curve_inputs : std::nullopt, after);
}

bool Application::hasNewPicture()
{
    if (!m_comparison->isOn())
        return m_pictures->hasPicture() || m_late_picture;
    m_comparison->collect();
    return m_comparison->isReady();
}

void Application::takePicture()
{
    if (m_comparison->isOn())
        takePair();
    else
    {
        std::optional<FinishedPicture> finished = m_pictures->take();
        std::optional<FinishedPicture> late = std::exchange(m_late_picture, std::nullopt);
        if (!finished)
            finished = std::move(late);
        if (finished && finished->photo_number == m_editor->photoNumber())
        {
            const bool can_be_kept = finished->picture &&
                std::holds_alternative<std::shared_ptr<gpu::DisplayPicture>>(*finished->picture);
            m_on_screen = can_be_kept ? finished : std::nullopt;
            if (showPicture(*finished, gpu::PictureSide::Edited) && !finished->has_detail &&
                finished->number == m_requests.last())
            {
                m_asked.number = m_requests.nextFinished();
                m_asked.render.may_be_unfinished = false;
                if (const core::Document * document = m_editor->document(); document && document->isOnlyShown())
                    m_jpegs->request(m_asked, document->photo(), document->info());
                else
                    m_pictures->request(m_asked);
            }
        }
    }
    placePicture();
}

void Application::takePair()
{
    if (!m_comparison->isReady())
        return;
    Comparison::Pair pair = m_comparison->take();
    for (auto * picture : {&pair.edited, &pair.before})
    {
        const bool is_edited = picture == &pair.edited;
        const gpu::PictureSide side = is_edited ? gpu::PictureSide::Edited : gpu::PictureSide::Before;
        if (!*picture)
            continue;
        if (!showPicture(**picture, side))
            return stopComparison();
        PictureRequests & requests = is_edited ? m_requests : m_comparison->requestsBefore();
        if (!(*picture)->has_detail && (*picture)->number == requests.last())
            m_comparison->finish(side, requests);
    }
    if (m_pair_is_outdated)
        m_reasons.add(DrawReason::Zoom);
}

bool Application::showPicture(FinishedPicture & picture, gpu::PictureSide side)
{
    const bool is_edited = side == gpu::PictureSide::Edited;
    if (m_shown.photo_number != picture.photo_number)
        m_shown.region.reset();
    if (is_edited)
        m_shown.number = picture.number;
    m_shown.photo_number = picture.photo_number;
    const model::Result<void> shown = picture.picture ? m_graphics->show(std::move(*picture.picture), side) :
        std::unexpected(picture.picture.error());
    if (!shown)
    {
        std::fprintf(stderr, "Picture %llu: %s\n", static_cast<unsigned long long>(picture.number),
            shown.error().message.c_str());
        m_editor->showNotice(couldNotShow(shown.error()));
        return false;
    }
    m_shown.region = picture.render.region;
    m_shown.geometry = picture.geometry;
    if (is_edited)
    {
        m_statistics = picture.statistics;
        if (!m_before)
            m_fringes_missing = picture.fringes_missing;
        m_ui->showHistogram(m_statistics.transform(shapeOf));
        showTones();
    }
    if (picture.detail_skipped && std::exchange(m_told_detail_skipped, picture.photo_number) != picture.photo_number)
        m_editor->showNotice(detailSkipped());
    m_ui->show(content());
    if (m_first_picture == 0.0)
        m_first_picture = system::millisecondsSinceStart();
    return true;
}

void Application::placePicture()
{
    m_ui->placePicture(pictureOutline());
    if (!m_comparison->isShown())
        return m_ui->splitPicture(std::nullopt);
    CompareLine & line = m_comparison->line();
    line.setRoom(visiblePart(m_view.place({}), m_view.canvas()), LINE_MARGIN * windowScale());
    m_ui->splitPicture(Ui::Split{line.room(), line.position(), line.isDragging()});
}

std::shared_ptr<const model::EditState> Application::pictureState() const
{
    return m_before ? m_before->state : m_editor->shownState();
}

std::shared_ptr<const model::EditState> Application::stateBefore() const
{
    const core::Document * document = m_editor->document();
    if (!document)
        return nullptr;
    model::EditState state = *document->history().entries().front().state;
    state.framing = m_editor->shownState()->framing;
    return std::make_shared<const model::EditState>(std::move(state));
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
    stopComparison();
    if (m_before)
        m_before.reset();
    else if (const auto state = stateBefore(); state && *state != *m_editor->shownState())
    {
        setTool(Tool::None);
        m_before = Before{state, m_editor->document()->revision()};
    }
    m_before_toggled = true;
}

void Application::toggleComparison()
{
    if (isOnlyShown())
        return m_editor->showNotice(simple("notice.jpeg_only_shown"));
    leaveControls();
    if (m_comparison->isOn())
        return stopComparison();
    const auto state = stateBefore();
    if (!state || *state == *m_editor->shownState())
        return;
    setTool(Tool::None);
    m_before.reset();
    m_comparison->start(m_requests.last());
    m_requests.askAgain();
}

void Application::stopComparison()
{
    if (!m_comparison->isOn())
        return;
    Comparison::Left left = m_comparison->stop();
    m_on_screen = std::move(left.edited);
    m_kept = std::move(left.before);
    m_late_picture = std::move(left.late);
    m_pair_is_outdated = false;
    if (const auto hidden = m_graphics->hideBefore(); !hidden)
        fail(hidden.error());
    m_reasons.add(DrawReason::Picture);
}

void Application::updateBefore()
{
    const core::Document * document = m_editor->document();
    if (m_in_gallery || !document || m_tool != Tool::None)
        stopComparison();
    if (m_before && (m_in_gallery || !document || document->revision() != m_before->revision || m_editor->isChanging() ||
        m_tool != Tool::None))
    {
        m_before.reset();
        m_before_toggled = true;
    }
}

PictureOutline Application::pictureOutline() const
{
    if (!m_shown.region || m_shown.photo_number != m_editor->photoNumber())
        return {};
    if (m_crop_view)
        return outlineOf(m_shown.geometry, *m_shown.region, *m_crop_view, false);
    if (m_shown.geometry == m_image_geometry)
        return outlineOf(m_view.place(*m_shown.region));
    return outlineOf(m_shown.geometry, *m_shown.region, viewIn(m_image_geometry, m_view.place({})), true);
}

void Application::paint()
{
    if (m_drawing)
        return;
    m_drawing = true;
    m_prepared = false;
    takePicture();
    takeTones();
    m_ui->context().Update();
    const auto drawn = m_graphics->draw(windowPixels(), [this] { m_ui->context().Render(); });
    m_drawing = false;
    if (!drawn)
        return fail(drawn.error());
    if (!*drawn)
        return;
    ++m_frames;
    if (m_first_frame == 0.0)
        m_first_frame = system::millisecondsSinceStart();
    if (m_options.log_frames)
        std::fprintf(stderr, "Frame %d: %s\n", m_frames, m_frame_reasons.c_str());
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
                m_tool == Tool::Spots ? m_spots->click(*m_pick) : pickWhiteBalance(*m_pick);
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
    const KeyCommand command = commandFor(event.key);
    if (command == KeyCommand::None)
        RmlSDL::InputEventHandler(&m_ui->context(), m_window.get(), event);
    else if (!event.key.repeat || canRepeat(command))
        run(command);
    m_reasons.add(DrawReason::Key);
}

KeyCommand Application::commandFor(const SDL_KeyboardEvent & event) const
{
    const KeyCommand command = keyCommand({.key = specialKey(event.key),
        .control = (event.mod & SDL_KMOD_CTRL) != 0,
        .shift = (event.mod & SDL_KMOD_SHIFT) != 0,
        .alt = (event.mod & SDL_KMOD_ALT) != 0}, m_ui->isTyping());
    const bool for_grid = command >= KeyCommand::Up && command <= KeyCommand::SelectAll;
    if (m_ui->isOnCurve() && !m_in_gallery && (command == KeyCommand::Left || command == KeyCommand::Right))
        return KeyCommand::None;
    if (m_ui->isOnCurve() && !m_in_gallery && command == KeyCommand::Recycle)
        return KeyCommand::None;
    const bool ends_crop = command == KeyCommand::Enter && m_tool == Tool::Crop;
    if ((for_grid && !m_in_gallery && !ends_crop) || (command == KeyCommand::Enter && m_ui->isOnButton()))
        return KeyCommand::None;
    return command;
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
    if (m_crop->isDragging())
        m_crop->move(point);
    else if (m_tool == Tool::Crop && event.motion.state == 0)
        m_ui->showCropPointer(m_crop->partAt(point));
    if (m_spots->isDragging())
        m_spots->move(point);
    else if (m_tool == Tool::Spots && event.motion.state == 0)
        m_ui->showSpotPointer(m_spots->partAt(point));
    if (m_comparison->line().move(point.x))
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
        !m_comparison->line().isDragging();
    if (before != m_ui->context().GetHoverElement() || drags_ui)
        m_reasons.add(DrawReason::Pointer);
}

void Application::stopPointer()
{
    m_curve->release();
    m_spots->release();
    m_editor->releaseSlider();
    m_crop->release();
    m_comparison->line().release();
    if (m_panning)
        m_reasons.add(DrawReason::Zoom);
    m_panning.reset();
    m_pick.reset();
}

void Application::setTool(Tool tool, bool keep_crop)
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
    if (m_tool == Tool::Crop)
        keep_crop ? m_crop->commit() : m_crop->cancel();
    m_crop_picture = {};
    m_tool = tool == Tool::Crop && !m_crop->start() ? Tool::None : tool;
    if (m_tool == Tool::Spots)
        m_spots->start();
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
    if (!document || !on_photo || !m_shown.region || m_shown.photo_number != m_editor->photoNumber())
        return;
    if (m_shown.geometry != document->geometry() || m_image_geometry != document->geometry())
        return m_editor->showNotice(simple("notice.photo_has_changed"));
    const double radius = PICK_RADIUS * windowScale() / m_view.zoom() /
        document->info().sensor.linearization.active_area.w;
    m_editor->pickWhiteBalance(document->revision(), *on_photo, float(std::min(radius, 1.0)));
}

bool Application::run(KeyCommand command)
{
    if (m_in_gallery && (m_explorer->run(command) || moveInGallery(command)))
        return true;
    const bool zooms = command >= KeyCommand::ZoomFit && command <= KeyCommand::ToggleZoom;
    if (zooms && m_tool == Tool::Crop) // it always shows the whole photo
        return true;
    if (command == KeyCommand::Recycle && m_tool == Tool::Spots)
        command = KeyCommand::RemoveSpot;
    const model::Point middle{m_view.canvas().width * 0.5f, m_view.canvas().height * 0.5f};
    switch (command)
    {
    case KeyCommand::None: return false;
    case KeyCommand::Undo:
        if (m_ui->dropTypedText())
            break;
        m_tool == Tool::Crop ? m_crop->undo() : m_editor->undo();
        break;
    case KeyCommand::Redo: m_tool == Tool::Crop ? m_crop->redo() : m_editor->redo(); break;
    case KeyCommand::OpenFolder: choosePath(true); break;
    case KeyCommand::OpenPhoto: choosePath(false); break;
    case KeyCommand::ShowGallery: showGallery(); break;
    case KeyCommand::ShowEditor: showEditor(); break;
    case KeyCommand::Search:
        showGallery();
        prepare();
        m_ui->focusSearch();
        break;
    case KeyCommand::ToggleFolders:
        if (m_in_gallery)
            m_explorer->toggle();
        break;
    case KeyCommand::ToggleInfo:
        if (m_in_gallery)
            m_explorer->toggleInfo();
        break;
    case KeyCommand::Left: openNeighbour(-1); break;
    case KeyCommand::Right: openNeighbour(1); break;
    case KeyCommand::Up:
    case KeyCommand::Down:
    case KeyCommand::PageUp:
    case KeyCommand::PageDown:
    case KeyCommand::First:
    case KeyCommand::Last:
    case KeyCommand::SelectLeft:
    case KeyCommand::SelectRight:
    case KeyCommand::SelectUp:
    case KeyCommand::SelectDown:
    case KeyCommand::SelectPageUp:
    case KeyCommand::SelectPageDown:
    case KeyCommand::SelectFirst:
    case KeyCommand::SelectLast:
    case KeyCommand::SelectAll: return false;
    case KeyCommand::Enter: leaveCrop(); break;
    case KeyCommand::CopySettings: changeSettings(SettingsAction::Copy, m_files->currentPhoto()); break;
    case KeyCommand::PasteSettings: changeSettings(SettingsAction::Paste, m_files->chosenPhotos()); break;
    case KeyCommand::ChooseSettings: changeSettings(SettingsAction::Choose, m_files->chosenPhotos()); break;
    case KeyCommand::Cancel: cancel(); break;
    case KeyCommand::ZoomFit: m_view.zoomTo(0.0, middle); break;
    case KeyCommand::ZoomFull: m_view.zoomTo(1.0, middle); break;
    case KeyCommand::ToggleZoom: m_view.zoomTo(m_view.isFit() ? 1.0 : 0.0, middle); break;
    case KeyCommand::FullScreen: toggleFullScreen(); break;
    case KeyCommand::MarkClipping: act(UiAction::MarkClipping); break;
    case KeyCommand::ShowBefore: act(UiAction::ShowBefore); break;
    case KeyCommand::Compare: act(UiAction::Compare); break;
    case KeyCommand::PickWhiteBalance: act(UiAction::PickWhiteBalance); break;
    case KeyCommand::Crop: setTool(m_tool == Tool::Crop ? Tool::None : Tool::Crop); break;
    case KeyCommand::Spots: setTool(m_tool == Tool::Spots ? Tool::None : Tool::Spots); break;
    case KeyCommand::RemoveSpot:
    case KeyCommand::ToggleCircles:
        if (m_tool == Tool::Spots)
            command == KeyCommand::RemoveSpot ? m_spots->removeSelected() : m_spots->toggleCircles();
        break;
    case KeyCommand::TurnLeft: turn(-1); break;
    case KeyCommand::TurnRight: turn(1); break;
    case KeyCommand::Export: exportPhotos(m_files->chosenPhotos()); break;
    case KeyCommand::Import: importPhotos(); break;
    case KeyCommand::Rename:
    case KeyCommand::Recycle:
    case KeyCommand::Menu:
    case KeyCommand::NewFolder:
        if (!m_in_gallery)
            leaveCrop();
        return m_files->run(command);
    case KeyCommand::Rate0:
    case KeyCommand::Rate1:
    case KeyCommand::Rate2:
    case KeyCommand::Rate3:
    case KeyCommand::Rate4:
    case KeyCommand::Rate5:
        markPhotos(m_files->chosenPhotos(), {.rating = int(command) - int(KeyCommand::Rate0)});
        break;
    case KeyCommand::Pick: markPhotos(m_files->chosenPhotos(), {.flag = core::Flag::Picked}); break;
    case KeyCommand::Reject: markPhotos(m_files->chosenPhotos(), {.flag = core::Flag::Rejected}); break;
    case KeyCommand::Unflag: markPhotos(m_files->chosenPhotos(), {.flag = core::Flag::None}); break;
    }
    return true;
}

/// False for commands that mean the same everywhere.
bool Application::moveInGallery(KeyCommand command)
{
    const auto move = [this](GridMove direction, bool extends = false) {
        m_ui->gallery().move(*m_gallery, direction, extends);
        return true;
    };
    switch (command)
    {
    case KeyCommand::Left: return move(GridMove::Left);
    case KeyCommand::Right: return move(GridMove::Right);
    case KeyCommand::Up: return move(GridMove::Up);
    case KeyCommand::Down: return move(GridMove::Down);
    case KeyCommand::PageUp: return move(GridMove::PageUp);
    case KeyCommand::PageDown: return move(GridMove::PageDown);
    case KeyCommand::First: return move(GridMove::First);
    case KeyCommand::Last: return move(GridMove::Last);
    case KeyCommand::SelectLeft: return move(GridMove::Left, true);
    case KeyCommand::SelectRight: return move(GridMove::Right, true);
    case KeyCommand::SelectUp: return move(GridMove::Up, true);
    case KeyCommand::SelectDown: return move(GridMove::Down, true);
    case KeyCommand::SelectPageUp: return move(GridMove::PageUp, true);
    case KeyCommand::SelectPageDown: return move(GridMove::PageDown, true);
    case KeyCommand::SelectFirst: return move(GridMove::First, true);
    case KeyCommand::SelectLast: return move(GridMove::Last, true);
    case KeyCommand::SelectAll: m_gallery->selectAll(); return true;
    case KeyCommand::Enter:
        if (m_gallery->positionOf(m_gallery->current()) >= 0)
            openPhoto(m_gallery->current());
        return true;
    case KeyCommand::Undo:
        if (!m_ui->isTyping())
            m_steps->undo();
        return true;
    case KeyCommand::Redo:
        if (!m_ui->isTyping())
            m_steps->redo();
        return true;
    case KeyCommand::ZoomFit:
    case KeyCommand::ZoomFull:
    case KeyCommand::ToggleZoom:
    case KeyCommand::MarkClipping:
    case KeyCommand::ShowBefore:
    case KeyCommand::Compare:
    case KeyCommand::PickWhiteBalance:
    case KeyCommand::Crop:
    case KeyCommand::Spots:
    case KeyCommand::ToggleCircles:
    case KeyCommand::TurnLeft:
    case KeyCommand::TurnRight: return true;
    default: return false;
    }
}

void Application::cancel()
{
    if (m_crop->cancelDrag() || m_spots->cancelDrag())
        return;
    if (m_editor->isChanging())
        m_editor->cancelChange();
    else if (!m_help.empty())
        m_help.clear();
    else if (!m_in_gallery && m_before)
        toggleBefore();
    else if (m_comparison->isOn())
        stopComparison();
    else if (m_tool == Tool::Picker || m_tool == Tool::Spots)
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
        std::array<SDL_DialogFileFilter, 2> filters{};
    };
    if (m_dialog_open->exchange(true))
        return;
    const auto answered = [](void * data, const char * const * files, int) {
        const std::unique_ptr<Answer> answer(static_cast<Answer *>(data));
        answer->open->store(false);
        if (!files)
            answer->later([error = std::string(SDL_GetError())](Editor & editor) {
                std::fprintf(stderr, "File dialog: %s\n", error.c_str());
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
    answer->filters = {{{answer->photos.c_str(), "cr2;cr3;nef;arw;orf;dng;jpg;jpeg"}, {answer->all_files.c_str(), "*"}}};
    if (folder)
        SDL_ShowOpenFolderDialog(answered, answer, m_window.get(), location, false);
    else
        SDL_ShowOpenFileDialog(answered, answer, m_window.get(), answer->filters.data(),
            int(answer->filters.size()), location, false);
}

void Application::startFileTasks()
{
    m_files = std::make_unique<FileTasks>(*m_workspace, *m_ui, *m_dialogs, *m_progress, *m_gallery, *m_explorer, *m_editor,
        FileTasks::Callbacks{.on_change = [this] { m_reasons.add(DrawReason::Gallery); },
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
            }});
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
                    std::fprintf(stderr, "%s\n", written.error().message.c_str());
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
                    std::fprintf(stderr, "%s\n", written.error().message.c_str());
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
                    std::fprintf(stderr, "%s\n", written.error().message.c_str());
            },
            .prepare = prepared});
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
    if (m_in_gallery)
    {
        const core::Mark & mark = m_gallery->photos()[size_t(m_gallery->current())].mark;
        return markPhotos(m_files->chosenPhotos(), {.flag = mark.flag == flag ? core::Flag::None : flag});
    }
    if (const core::Document * document = m_editor->document())
        markPhotos(m_files->currentPhoto(), {.flag = document->mark().flag == flag ? core::Flag::None : flag});
}

void Application::runFileAction(const std::string & name)
{
    m_files->act(name);
}

void Application::openContextMenu(const SDL_MouseButtonEvent & event)
{
    if (m_dialogs->isOpen())
        return;
    const float density = SDL_GetWindowPixelDensity(m_window.get());
    const model::Point point{event.x * density, event.y * density};
    m_files->openMenu(m_ui->context().GetElementAtPoint({point.x, point.y}), point);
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

void Application::act(UiAction action)
{
    switch (action)
    {
    case UiAction::OpenFolder: choosePath(true); break;
    case UiAction::OpenPhoto: choosePath(false); break;
    case UiAction::ShowGallery: showGallery(); break;
    case UiAction::ShowEditor: showEditor(); break;
    case UiAction::Previous: openNeighbour(-1); break;
    case UiAction::Next: openNeighbour(1); break;
    case UiAction::TogglePick: toggleFlag(core::Flag::Picked); break;
    case UiAction::ToggleReject: toggleFlag(core::Flag::Rejected); break;
    case UiAction::ReverseOrder: m_gallery->sort({m_gallery->sorting().by, !m_gallery->sorting().descending}); break;
    case UiAction::MeasureSharpness: m_sharpness->start(); break;
    case UiAction::StopMeasuring: m_sharpness->stop(); break;
    case UiAction::ShowFolder: m_gallery->showAll(false); break;
    case UiAction::ShowAll: m_gallery->showAll(true); break;
    case UiAction::FilterPicked: m_filters->toggleFlag(core::Flag::Picked); break;
    case UiAction::FilterUnflagged: m_filters->toggleFlag(core::Flag::None); break;
    case UiAction::FilterRejected: m_filters->toggleFlag(core::Flag::Rejected); break;
    case UiAction::ClearFilter: m_filters->clear(); break;
    case UiAction::ToggleFolders: m_explorer->toggle(); break;
    case UiAction::ToggleSubfolders: m_explorer->toggleSubfolders(); break;
    case UiAction::ToggleInfo: m_explorer->toggleInfo(); break;
    case UiAction::ClearSearch:
        search({});
        m_filters->clear();
        break;
    case UiAction::CopySettings: run(KeyCommand::CopySettings); break;
    case UiAction::PasteSettings: run(KeyCommand::PasteSettings); break;
    case UiAction::ClearSelection: m_gallery->select(m_gallery->current()); break;
    case UiAction::Undo: run(KeyCommand::Undo); break;
    case UiAction::Redo: run(KeyCommand::Redo); break;
    case UiAction::ResetAll:
        leaveCrop();
        m_editor->resetAll();
        break;
    case UiAction::DismissNotice: m_editor->dismissNotice(); break;
    case UiAction::ZoomFit: run(KeyCommand::ZoomFit); break;
    case UiAction::ZoomFull: run(KeyCommand::ZoomFull); break;
    case UiAction::MarkClipping:
        m_marks_clipping = !m_marks_clipping;
        m_graphics->markClipping(m_marks_clipping);
        break;
    case UiAction::ShowBefore:
        if (m_tool != Tool::Crop)
            toggleBefore();
        break;
    case UiAction::Compare:
        if (m_tool != Tool::Crop)
            toggleComparison();
        break;
    case UiAction::Adjust: setTool(Tool::None); break;
    case UiAction::Crop: setTool(Tool::Crop); break;
    case UiAction::Spots: setTool(Tool::Spots); break;
    case UiAction::ToggleCircles: run(KeyCommand::ToggleCircles); break;
    case UiAction::RemoveSpot: run(KeyCommand::RemoveSpot); break;
    case UiAction::TurnLeft: turn(-1); break;
    case UiAction::TurnRight: turn(1); break;
    case UiAction::SwapCropSides: m_crop->swapSides(); break;
    case UiAction::ResetCrop: m_crop->reset(); break;
    case UiAction::CancelCrop: setTool(Tool::None, false); break;
    case UiAction::FinishCrop: leaveCrop(); break;
    case UiAction::PickWhiteBalance: setTool(m_tool == Tool::Picker ? Tool::None : Tool::Picker); break;
    case UiAction::AutoWhiteBalance: m_editor->autoWhiteBalance(); break;
    case UiAction::Export: run(KeyCommand::Export); break;
    case UiAction::Import: run(KeyCommand::Import); break;
    case UiAction::Minimise: SDL_MinimizeWindow(m_window.get()); break;
    case UiAction::Maximise:
        if (const SDL_WindowFlags flags = SDL_GetWindowFlags(m_window.get()); flags & SDL_WINDOW_FULLSCREEN)
            toggleFullScreen();
        else if (flags & SDL_WINDOW_MAXIMIZED)
            SDL_RestoreWindow(m_window.get());
        else
            SDL_MaximizeWindow(m_window.get());
        break;
    case UiAction::Close: m_running = false; break;
    }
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
    showTones();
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
    if (m_tool == Tool::Spots && m_spots->press(point))
        return;
    if (!m_view.isFit())
        m_panning = point;
    if (m_tool == Tool::Picker || m_tool == Tool::Spots)
        m_pick = point;
}

void Application::pressCompareLine(model::Point point)
{
    m_comparison->line().press(point.x);
}

void Application::centreCompareLine()
{
    m_comparison->line().centre();
}

void Application::pressCrop(model::Point point)
{
    m_crop->press(point);
}

void Application::chooseCropRatio(const std::string & name)
{
    if (const auto ratio = findCropRatio(name))
        m_crop->chooseRatio(*ratio);
}

void Application::doubleClickPhoto(model::Point point)
{
    if (m_tool == Tool::Picker || m_tool == Tool::Spots)
        return;
    m_panning.reset();
    if (m_editor->document())
        m_view.zoomTo(m_view.isFit() ? 1.0 : 0.0, point);
}

void Application::turnWheel(float steps, model::Point point)
{
    if (m_tool == Tool::Spots && m_spots->turnWheel(steps, point))
        return;
    if (m_editor->document() && m_tool != Tool::Crop)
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
    return *m_comparison;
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
    return m_shown.number;
}

uint64_t Application::requestedPicture() const
{
    return m_requests.last();
}

double Application::firstFrameTime() const
{
    return m_first_frame;
}

double Application::firstPictureTime() const
{
    return m_first_picture;
}
}
