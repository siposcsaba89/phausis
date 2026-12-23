#include "app/application.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <core/edit_files.h>
#include <core/file_system.h>
#include <rawio/photo_files.h>
#include <rawio/profile_files.h>
#include "app/resources.h"
#include "logic/messages.h"
#include "system/system.h"

namespace desktop
{
namespace
{
constexpr model::Size WANTED_SIZE{1600, 900};
constexpr model::Size SMALLEST_SIZE{820, 520};
constexpr size_t FILE_THREADS = 2;
/// A picture that is ready within this time appears in the same frame as the control that changed it.
constexpr double HOLD_TIME = 8.0;
constexpr float WHEEL_ZOOM = 1.25f;
constexpr double NEVER = std::numeric_limits<double>::infinity();

double now()
{
    return double(SDL_GetTicksNS()) * 1e-6;
}

std::optional<model::ParamId> idOf(const std::string & param)
{
    const core::ParamInfo * info = core::findParam(param);
    return info ? std::optional(info->id) : std::nullopt;
}
}

model::Result<std::unique_ptr<Application>> Application::create(StartOptions options, Parts parts)
{
    std::unique_ptr<Application> application(new Application(std::move(options), std::move(parts)));
    if (const auto started = application->start(); !started)
        return std::unexpected(started.error());
    return application;
}

Application::Application(StartOptions options, Parts parts) :
    m_options(std::move(options)), m_parts(std::move(parts))
{
}

Application::~Application()
{
    SDL_RemoveEventWatch(watchResize, this);
    if (m_ui)
        m_ui->leaveTextField();
    // The renderer can wait for a shared image, and its pictures need the device.
    if (m_graphics && m_graphics->sharedPictures())
        m_graphics->sharedPictures()->stop();
    m_pictures.reset();
    m_editor.reset();
    m_workspace.reset();
    m_workers.reset();
    m_parts = {};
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
    if (!createWindow())
        return std::unexpected(model::Error{model::ErrorCode::IoFailure, SDL_GetError()});
    auto graphics = gpu::Graphics::create(m_window.get(), m_options.graphics);
    if (!graphics)
        return std::unexpected(graphics.error());
    m_graphics = std::move(*graphics);
    auto ui = Ui::create(m_window.get(), m_graphics->renderer(), m_graphics->picture(), *this);
    if (!ui)
        return std::unexpected(ui.error());
    m_ui = std::move(*ui);
    startCore();
    m_pictures = m_parts.pictures ? m_parts.pictures(*m_graphics, m_wake_up.signal()) :
        std::make_unique<RendererPictures>(m_parts.renderer, m_wake_up.signal());

    if (!m_options.native_title_bar)
        m_own_title_bar = m_title_bar.install(m_window.get(),
            [this](int x, int y) { return m_ui->titleBarArea(x, y); },
            [this, wake = m_wake_up.signal()] {
                m_reasons.add(DrawReason::WindowState);
                wake();
            });
    if (m_options.photo)
        open(*m_options.photo);
    refreshSize();
    SDL_AddEventWatch(watchResize, this);
    m_reasons.add(DrawReason::Start);
    drawNow();
    if (!m_options.hidden)
        SDL_ShowWindow(m_window.get());
    return {};
}

void Application::startCore()
{
    const std::array profile_folders{programFolder() / "profiles"};
    rawio::ProfileFiles profiles = rawio::readProfileFiles(profile_folders);
    for (const std::string & problem : profiles.problems)
        std::fprintf(stderr, "%s\n", problem.c_str());

    std::filesystem::path edits;
    if (char * folder = SDL_GetPrefPath(nullptr, "PixelLight"))
    {
        edits = fromUtf8(folder) / "edits";
        SDL_free(folder);
    }
    m_workers = std::make_shared<core::WorkerThreads>(FILE_THREADS);
    m_workspace = std::make_unique<core::Workspace>(core::Services{
        .source = std::make_shared<rawio::PhotoFiles>(),
        .renderer = m_parts.renderer,
        .files = std::make_shared<core::EditFiles>(std::make_shared<core::DiskFileSystem>(), edits),
        .workers = m_workers,
        .profiles = profiles.store,
        .wake = m_wake_up.signal()});
    m_editor = std::make_unique<Editor>(*m_workspace, m_workers, [this] { m_reasons.add(DrawReason::Edit); });
    if (!profiles.problems.empty())
        m_editor->showNotice("Some camera profiles could not be read, so colours can look different.");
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

bool Application::close()
{
    SDL_HideWindow(m_window.get());
    m_editor->cancelChange();
    m_ui->leaveTextField();
    m_workspace->close();
    m_workspace->waitUntilClosed();
    const std::vector<model::PhotoId> unsaved = m_workspace->unsavedPhotos();
    if (unsaved.empty())
        return true;

    const std::string text = std::string(unsaved.size() == 1 ? "The edits of " + fileName(unsaved.front()) :
        "The edits of " + std::to_string(unsaved.size()) + " photos") +
        " could not be saved. Check that the drive is connected and has free space.";
    const SDL_MessageBoxButtonData buttons[] = {{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 0, "Try again"},
                                                {0, 1, "Close without saving"}};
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
            "The graphics chip stopped working. Your edits are saved now, and PixelLight closes. "
            "Please start it again.", m_window.get());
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
    return m_editor->opening().empty() && !isMoving() && !m_reasons.any() && !m_prepared &&
        !m_pictures->hasPicture() && m_shown.number == m_requests.last() &&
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
    }
    if (const std::optional<core::Time> deadline = m_workspace->nextDeadline())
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
    if (paused || !m_running)
        return m_running;

    if (now() >= ui_due - 1.0)
        m_reasons.add(DrawReason::UiTimer);
    if (m_view.isMoving())
        m_reasons.add(DrawReason::Zoom);
    if (m_pictures->hasPicture())
        m_reasons.add(DrawReason::Picture);
    if (!m_prepared && m_reasons.any())
        prepare();
    if (m_prepared && (m_pictures->hasPicture() || now() >= m_hold_until))
        paint();
    return m_running;
}

void Application::open(const std::filesystem::path & file)
{
    m_editor->open(file);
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
    WindowContent content = describeWindow(*m_editor, m_view);
    const SDL_WindowFlags flags = SDL_GetWindowFlags(m_window.get());
    content.badge = m_options.badge;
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
    if (m_view_photo != m_editor->photoNumber())
    {
        m_view_photo = m_editor->photoNumber();
        if (const core::Document * document = m_editor->document())
            m_view.setPhoto(photoSize(*document));
        m_panning.reset();
        m_ui->placePicture(std::nullopt);
    }
    m_ui->show(content());
    m_ui->update();
    if (const model::Size canvas = m_ui->canvasSize(); canvas != m_view.canvas())
    {
        m_view.setCanvas(canvas);
        m_ui->show(content());
        m_ui->update();
    }
    requestPicture();
    m_prepared = true;
}

void Application::requestPicture()
{
    m_hold_until = 0.0;
    const core::Document * document = m_editor->document();
    if (!document || m_view.canvas().width <= 0 || m_view.canvas().height <= 0)
        return;
    model::RenderRequest request = document->renderRequest(m_editor->shownState());
    request.region = m_view.region();
    request.output_size = pictureSize(m_view.size(), m_pictures->copies(), isMoving());
    const std::optional<uint64_t> number = m_requests.next(m_editor->photoNumber(), request);
    if (!number)
        return;
    m_pictures->request({*number, m_editor->photoNumber(), std::move(request)});
    m_hold_until = now() + HOLD_TIME;
}

void Application::takePicture()
{
    std::optional<FinishedPicture> finished = m_pictures->take();
    if (finished && finished->photo_number == m_editor->photoNumber())
    {
        if (m_shown.photo_number != finished->photo_number)
            m_shown.region.reset();
        m_shown.number = finished->number;
        m_shown.photo_number = finished->photo_number;
        model::Result<void> shown = finished->picture ? m_graphics->show(std::move(*finished->picture)) :
            std::unexpected(finished->picture.error());
        if (!shown)
        {
            std::fprintf(stderr, "Picture %llu: %s\n", static_cast<unsigned long long>(finished->number),
                shown.error().message.c_str());
            m_editor->showNotice(couldNotShow(shown.error()));
        }
        else
        {
            m_shown.region = finished->region;
            if (m_first_picture == 0.0)
                m_first_picture = system::millisecondsSinceStart();
        }
    }
    if (m_shown.region && m_shown.photo_number == m_editor->photoNumber())
        m_ui->placePicture(m_view.place(*m_shown.region));
}

void Application::paint()
{
    if (m_drawing)
        return;
    m_drawing = true;
    m_prepared = false;
    takePicture();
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
            stopPointer();
        [[fallthrough]];
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP:
        RmlSDL::InputEventHandler(&m_ui->context(), m_window.get(), event);
        m_reasons.add(DrawReason::Pointer);
        break;
    case SDL_EVENT_DROP_FILE:
        if (event.drop.data)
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
        stopPointer();
        m_editor->finishKeys();
        [[fallthrough]];
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
    case SDL_EVENT_WINDOW_MAXIMIZED:
    case SDL_EVENT_WINDOW_RESTORED:
    case SDL_EVENT_WINDOW_ENTER_FULLSCREEN: m_reasons.add(DrawReason::WindowState); break;
    default: break;
    }
}

void Application::handleKey(SDL_Event & event)
{
    const KeyPress press{.key = event.key.key == SDLK_F11 ? uint32_t(KeyPress::F11) : event.key.key,
        .control = (event.key.mod & SDL_KMOD_CTRL) != 0,
        .shift = (event.key.mod & SDL_KMOD_SHIFT) != 0,
        .alt = (event.key.mod & SDL_KMOD_ALT) != 0};
    const KeyCommand command = keyCommand(press, m_ui->isTyping());
    if (command == KeyCommand::None)
        RmlSDL::InputEventHandler(&m_ui->context(), m_window.get(), event);
    else if (!event.key.repeat || command == KeyCommand::Undo || command == KeyCommand::Redo)
        run(command);
    m_reasons.add(DrawReason::Key);
}

void Application::handleMotion(SDL_Event & event)
{
    const float density = SDL_GetWindowPixelDensity(m_window.get());
    const model::Point pointer{event.motion.x * density, event.motion.y * density};
    const Rml::Element * before = m_ui->context().GetHoverElement();
    RmlSDL::InputEventHandler(&m_ui->context(), m_window.get(), event);
    if (m_editor->isChanging())
        m_editor->moveSlider(m_ui->pointerOnSlider(pointer.x));
    if (m_panning)
    {
        const model::Point point = m_ui->canvasPoint(pointer.x, pointer.y);
        m_view.pan(point.x - m_panning->x, point.y - m_panning->y);
        m_panning = point;
        m_reasons.add(DrawReason::Zoom);
    }
    if (before != m_ui->context().GetHoverElement() || (m_ui->isTyping() && event.motion.state != 0))
        m_reasons.add(DrawReason::Pointer);
}

void Application::stopPointer()
{
    m_editor->releaseSlider();
    if (m_panning)
        m_reasons.add(DrawReason::Zoom);
    m_panning.reset();
}

bool Application::run(KeyCommand command)
{
    const model::Point middle{m_view.canvas().width * 0.5f, m_view.canvas().height * 0.5f};
    switch (command)
    {
    case KeyCommand::None: return false;
    case KeyCommand::Undo:
        if (!m_ui->dropTypedText())
            m_editor->undo();
        break;
    case KeyCommand::Redo: m_editor->redo(); break;
    case KeyCommand::Open: chooseFile(); break;
    case KeyCommand::Cancel: cancel(); break;
    case KeyCommand::ZoomFit: m_view.zoomTo(0.0, middle); break;
    case KeyCommand::ZoomFull: m_view.zoomTo(1.0, middle); break;
    case KeyCommand::ToggleZoom: m_view.zoomTo(m_view.isFit() ? 1.0 : 0.0, middle); break;
    case KeyCommand::FullScreen: toggleFullScreen(); break;
    }
    return true;
}

void Application::cancel()
{
    if (m_editor->isChanging())
        m_editor->cancelChange();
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

void Application::chooseFile()
{
    using Later = std::function<void(std::function<void(Editor &)>)>;
    struct Answer
    {
        Later later;
        std::shared_ptr<std::atomic<bool>> open;
    };
    if (m_dialog_open->exchange(true))
        return;
    static constexpr SDL_DialogFileFilter FILTERS[] = {{"Raw photos", "cr2;arw;orf;dng"}, {"All files", "*"}};
    const auto answered = [](void * data, const char * const * files, int) {
        const std::unique_ptr<Answer> answer(static_cast<Answer *>(data));
        answer->open->store(false);
        if (!files)
            answer->later([error = std::string(SDL_GetError())](Editor & editor) {
                std::fprintf(stderr, "File dialog: %s\n", error.c_str());
                editor.showNotice("The window for choosing a file could not be opened. Drop the photo here instead.");
            });
        else if (*files)
            answer->later([file = fromUtf8(*files)](Editor & editor) { editor.open(file); });
    };
    const core::Document * document = m_editor->document();
    const std::string folder = document ? core::toUtf8(document->photo().path.parent_path()) : std::string();
    SDL_ShowOpenFileDialog(answered, new Answer{m_editor->later(), m_dialog_open}, m_window.get(), FILTERS, 2,
        folder.empty() ? nullptr : folder.c_str(), false);
}

void Application::act(UiAction action)
{
    switch (action)
    {
    case UiAction::Open: chooseFile(); break;
    case UiAction::Undo: run(KeyCommand::Undo); break;
    case UiAction::Redo: run(KeyCommand::Redo); break;
    case UiAction::ResetAll: m_editor->resetAll(); break;
    case UiAction::DismissNotice: m_editor->dismissNotice(); break;
    case UiAction::ZoomFit: run(KeyCommand::ZoomFit); break;
    case UiAction::ZoomFull: run(KeyCommand::ZoomFull); break;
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
}

void Application::choose(const std::string & param, const std::string & choice)
{
    if (const auto id = idOf(param))
        m_editor->set(*id, choice);
}

void Application::enterText(const std::string & param, const std::string & text)
{
    const core::ParamInfo * info = core::findParam(param);
    if (!info)
        return;
    if (const std::optional<float> value = parseNumber(*info, text))
        m_editor->set(info->id, *value);
    else
        m_editor->showNotice("\"" + text + "\" is not a number.");
}

void Application::stepByKey(const std::string & param, int direction)
{
    if (const auto id = idOf(param))
        m_editor->stepByKey(*id, direction);
}

void Application::finishKeys()
{
    if (m_editor)
        m_editor->finishKeys();
}

void Application::pressPhoto(model::Point point)
{
    if (!m_view.isFit())
        m_panning = point;
}

void Application::doubleClickPhoto(model::Point point)
{
    m_panning.reset();
    if (m_editor->document())
        m_view.zoomTo(m_view.isFit() ? 1.0 : 0.0, point);
}

void Application::turnWheel(float steps, model::Point point)
{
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

Editor & Application::editor()
{
    return *m_editor;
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
