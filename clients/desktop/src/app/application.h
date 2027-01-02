#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include <SDL3/SDL.h>
#include <common/program.h>
#include <common/settings_store.h>
#include <core/file_system.h>
#include <core/workspace.h>
#include "app/dialogs.h"
#include "app/explorer.h"
#include "app/export_dialog.h"
#include "app/file_tasks.h"
#include "app/filter_tasks.h"
#include "app/folder_dialog.h"
#include "app/idle_thumbnails.h"
#include "app/import_dialog.h"
#include "app/job_progress.h"
#include "app/large_view.h"
#include "app/main_loop.h"
#include <app/group_tasks.h>
#include <app/touch_gallery.h>
#include <app/layout_tasks.h>
#include "app/mark_tasks.h"
#include "app/next_photo.h"
#include "app/panel_tasks.h"
#include "app/part.h"
#include "app/picture_flow.h"
#include "app/report_tasks.h"
#include "app/resting_photo.h"
#include "app/screen_colour_tasks.h"
#include <app/side_by_side_view.h>
#include <app/touch_input.h>
#include <app/update_tasks.h>
#include "app/ui.h"
#include <app/window_place.h>
#include "gpu/graphics.h"
#include "logic/key_table.h"
#include "logic/crop_tool.h"
#include "logic/curve_tool.h"
#include "logic/draw_reasons.h"
#include "logic/editor.h"
#include "logic/gallery.h"
#include "logic/label_timer.h"
#include "logic/overview_map.h"
#include "logic/photo_counts.h"
#include "logic/photo_data.h"
#include "logic/picker_tool.h"
#include "logic/view.h"
#include "logic/window_content.h"
#include "system/screen_colours.h"
#include "system/title_bar.h"

namespace desktop
{
struct StartOptions
{
    std::shared_ptr<core::FileSystem> files = std::make_shared<core::DiskFileSystem>(); /// for all photo folders
    std::optional<std::filesystem::path> path; /// a photo or a folder
    std::optional<std::filesystem::path> thumbnail_cache; /// instead of the one of the user
    std::optional<std::filesystem::path> catalogue;
    std::optional<std::filesystem::path> settings_file; /// also instead of the one of the user
    std::string language; /// a code such as hu. Empty: the choice of the user
    std::string layout; /// the name of one, or automatic
    bool is_touch_device = false;
    bool native_title_bar = false;
    bool log_frames = false; /// names the reason of each frame
    bool offers_report = false; /// when the program ended unexpectedly the last time
    std::optional<std::filesystem::path> report_folder; /// for problem reports, instead of the desktop. Explorer does not show it
    std::optional<UpdateSource> updates;
    gpu::GraphicsOptions graphics;
    std::optional<ScreenChoice> screen_choice; /// instead of the one of the user
    ReadScreen read_screen = system::screenColours;

    model::Size window; /// empty for a size that fits the screen
    float scale = 0.0f; /// 0 for the one of the screen
    bool fits_scale = false; /// draws everything smaller in a window that is too small, where the system has the last word on its size
    bool hidden = false;
    bool focus = true;
    std::shared_ptr<core::ImportPlaces> places; /// instead of the cameras and cards of this computer
    std::string badge; /// always visible over the photo
    /// Input from other devices is ignored, so a script can run while somebody uses the computer.
    std::optional<uint32_t> only_input_from;
};

/// The renderer can use Graphics::display() and reads the photos from the source.
using CreateRenderer = std::function<std::shared_ptr<model::Renderer>(gpu::Graphics &, std::shared_ptr<model::PhotoSource>)>;

/// The window and its main loop. It draws only when there is a reason.
class Application final : private UiEvents
{
public:
    /// Before it, SDL must have started.
    static model::Result<std::unique_ptr<Application>> create(StartOptions options, CreateRenderer create_renderer);
    ~Application();
    Application(const Application &) = delete;
    Application & operator=(const Application &) = delete;

    void run();
    /// Waits for something to do and does it. False after the end.
    bool step(std::chrono::duration<double, std::milli> longest_wait);
    /// Saves the edits. False when the user wants to try again.
    bool close();

    /// A photo or a folder. The last call wins.
    void open(const std::filesystem::path & path);
    void showGallery();
    /// Opens the current photo when there is none in the editor.
    void showEditor();
    void toggleFullScreen();
    /// Nothing is loading, moving or waiting to be drawn.
    bool isSettled() const;
    /// Draws into an image instead of the window until it is called without a size.
    void drawToImage(std::optional<model::Size> size, float scale = 1.0f);

    SDL_Window * window() const { return m_window.get(); }
    Ui & ui() { return *m_ui; }
    const Texts & texts() const { return m_texts; }
    Editor & editor() { return *m_editor; }
    CurveTool & curve() { return *m_curve; }
    CropTool & crop() { return *m_crop; }
    SpotTool & spots() { return *m_spots; }
    GradientTool & gradients() { return *m_gradients; }
    const Comparison & comparison() const { return m_flow->comparison(); }
    Gallery & gallery() { return *m_gallery; }
    Explorer & explorer() { return *m_explorer; }
    FileTasks & files() { return *m_files; }
    ExportDialog & exporting() { return *m_export; }
    ImportDialog & importing() { return *m_import; }
    core::Workspace & workspace() { return *m_workspace; }
    Dialogs & dialogs() { return *m_dialogs; }
    const Shared & shared() const { return *m_shared; }
    LargeView & large() { return *m_large; }
    SideBySideView & sideBySide() { return *m_side_by_side; }
    TouchGallery & touchGallery() { return *m_touch_gallery; }
    bool isInGallery() const { return m_in_gallery; }
    Tool tool() const { return m_tool; }
    const View & view() const { return m_view; }
    gpu::Graphics & graphics() { return *m_graphics; }
    const Actions & actions() const { return m_actions; }
    const DrawReasons & reasons() const { return m_reasons; }
    int framesDrawn() const { return m_frames; }
    /// Of the picture on the screen.
    uint64_t shownPicture() const { return m_flow->shownPicture(); }
    uint64_t requestedPicture() const { return m_flow->requestedPicture(); }
    double firstFrameTime() const { return m_first_frame; } /// milliseconds since the start of the program
    double firstPictureTime() const { return m_flow->firstPictureTime(); }
private:
    struct WindowCloser
    {
        void operator()(SDL_Window * window) const { SDL_DestroyWindow(window); }
    };

    Application(StartOptions options, CreateRenderer create_renderer);
    model::Result<void> start();
    const Layout & layout() const;
    /// After its document was loaded.
    void useLayout();
    bool createWindow();
    /// Not in checks and measurements.
    bool remembersPlace() const;
    /// Asks first when an import would stop.
    void endByUser();
    void startCore(common::DataLock lock);
    void startPictures();
    /// A new feature needs one line here.
    void startParts();
    template <typename Feature, typename... Arguments>
    Feature & addPart(Arguments &&... arguments)
    {
        auto part = std::make_unique<Feature>(*m_shared, std::forward<Arguments>(arguments)...);
        Feature & feature = *part;
        m_parts.push_back(std::move(part));
        return feature;
    }

    void act(Action action) override;
    void pressSlider(const std::string & param, float pointer, float half_thumb) override;
    void resetControl(const std::string & param) override;
    void choose(const std::string & param, const std::string & choice) override;
    void openList(const std::string & name, Rml::Element & button) override;
    void toggleHelp(const std::string & topic) override;
    void toggleSection(const std::string & id) override;
    void openGroup(const std::string & id) override;
    void resetGroup(const std::string & id) override;
    void resizeSpot(int steps) override;
    void chooseCurveBackground(const std::string & name) override;
    void enterText(const std::string & param, const std::string & text) override;
    void stepByKey(const std::string & param, int direction) override;
    void finishKeys() override;
    void pressCurve(const CurvePointer & pointer) override;
    void doubleClickCurve() override;
    void stepCurveByKey(int right, int up) override;
    void selectCurvePoint(int step) override;
    void removeCurvePoint() override;
    void pressPhoto(model::Point point) override;
    void doubleClickPhoto(model::Point point) override;
    void pressCompareLine(model::Point point) override;
    void centreCompareLine() override;
    void chooseCropRatio(const std::string & name) override;
    void turnWheel(float steps, model::Point point) override;
    void clickPhoto(int photo, PhotoClick click) override;
    void clickTile(int tile, PhotoClick click) override;
    void clickDay(const PhotoDay & day, bool adds) override;
    void clickStar(int photo, int star) override;
    void clickStar(int star) override;
    void tapStar(int star) override;
    void tapFlag(Action action) override;
    void clickFilmstrip(float x) override;
    void pressFilmstrip(float x) override;
    void turnWheelOnFilmstrip(float steps) override;
    void setFilmHeight(float height) override;
    void pressLarge(model::Point point) override;
    void turnWheelOnLarge(float steps, model::Point point) override;
    void clickFilterStar(int star) override;
    void sortBy(const std::string & order) override;
    void clickGroup(int photo, GroupClick click) override;
    void clickBeside(const std::string & name, const Rml::Element & button, float x) override;
    void search(const std::string & text) override;
    void leaveSearch() override;

    static bool SDLCALL watchSystem(void * self, SDL_Event * event);
    void handle(SDL_Event & event);
    /// The system can end the program from now on.
    void leaveScreen();
    bool isIgnored(const SDL_Event & event) const;
    void handleKey(SDL_Event & event);
    void handleMotion(SDL_Event & event);
    std::optional<Action> actionFor(const SDL_KeyboardEvent & event) const;
    void addActions();
    void undo();
    void redo();
    bool canShowHistory() const;
    void showHistory();
    void zoomTo(double zoom);
    void openPhoto(int photo);
    void openNeighbour(int step);
    void openFolder(const std::filesystem::path & folder);
    /// Does nothing when it is shown already.
    void showFolder(const std::filesystem::path & folder);
    void openLastFolder();
    void updatePhotoData();
    void showImported(const core::Job & job, const std::filesystem::path & root);
    void cancel();
    void closePopups();
    /// Before controls disappear.
    void leaveControls();
    /// False when it is not the title of a section that can be moved.
    bool showSectionMenu(Rml::Element * element, model::Point place);
    void openMenuByKey();
    void hideLabel();
    /// Reads the RML file again, with other texts.
    void reloadWindow();
    /// Also when another program has changed them.
    void takeKeys();
    void toggleMaximised();
    void choosePath(bool folder);
    /// The function is called with the answer on the main thread, or never when the user chooses nothing.
    PathAnswer answerLater(std::function<void(std::filesystem::path)> chosen);
    /// Keeps what is not finished, also an open crop. False while the pointer still changes something.
    bool finishEdits();
    void openContextMenu(model::Point point, bool with_finger);
    /// One step up, as with the button of Android. From the gallery itself the program goes to the background.
    void goBack();
    /// Both undo the last step. False when there was none.
    bool closeView();
    bool endStep(bool keeps_crop);
    /// To the large view, when the editor was opened from there.
    void leaveEditor();
    void nameKeys();
    /// After the pointer has gone over a photo that fits into its area.
    void swipeTo(model::Point end);
    /// The open photo was moved or removed and the next document is being read, so the old picture stays for a moment.
    bool isWaitingForPhoto();
    void stopPointer();
    void takeHold();
    bool startZoomFrame(model::Point on_canvas, model::Point canvas_corner);
    void moveZoomFrame(model::Point pointer);
    void finishZoomFrame();
    bool dropZoomFrame();
    /// What the pointer is changing gets the value from before. A photo stays where it was moved to.
    void takeBackPointer();
    void pinch(const TouchAction & action);
    void endPinch();
    bool holdFinger(model::Point point);
    void connectTouch();
    /// Without a photo that can be changed there is only Tool::None. Leaving the crop tool commits the crop.
    void setTool(Tool tool, bool keep = true);
    void leaveCrop();
    /// The open one.
    PhotoTool & photoTool();
    /// Empty when there is no such slider, or no gradient is selected for it.
    std::optional<SliderTarget> targetOf(const std::string & param) const;
    void setGradientNumber(const LocalControl & control, float value);
    /// From pixels of the window to those of the photo area that is visible.
    model::Point pointOnPhoto(model::Point point) const;
    void turn(int quarters);
    void pickWhiteBalance(model::Point point);

    bool isPaused() const;
    /// The large view of the gallery is open.
    bool isLarge() const;
    bool isSideBySide() const;
    /// One of the two views fills the window.
    bool isGalleryCovered() const { return isLarge() || isSideBySide(); }
    /// Of the photo that fills the window.
    View & shownView();
    const View & shownView() const;
    bool isMoving() const;
    /// The pointer moves the visible part.
    bool isPanning() const;
    model::Size windowPixels() const;
    float windowScale() const;
    void refreshSize();
    WindowContent content() const;
    /// Brings the elements up to date and asks for the picture.
    void prepare();
    void paint();
    void drawNow();
    /// The editor shows a JPEG.
    bool isOnlyShown() const;
    void toggleBefore();
    void toggleComparison();
    void fail(const model::Error & error);

    StartOptions m_options;
    CreateRenderer m_create_renderer;
    std::shared_ptr<model::Renderer> m_renderer;
    std::unique_ptr<SDL_Window, WindowCloser> m_window;
    WakeUp m_wake_up;
    system::TitleBar m_title_bar;
    bool m_own_title_bar = false;
    std::unique_ptr<gpu::Graphics> m_graphics;
    Texts m_texts;
    std::unique_ptr<common::SettingsStore> m_settings;
    bool m_window_is_outdated = false;
    std::unique_ptr<Ui> m_ui;
    Actions m_actions;
    KeyTable m_keys;

    std::unique_ptr<common::Program> m_program;
    core::Workspace * m_workspace = nullptr; /// of the program
    std::unique_ptr<Editor> m_editor;
    std::unique_ptr<Explorer> m_explorer;
    std::unique_ptr<CurveTool> m_curve;
    PhotoTool m_no_tool;
    std::unique_ptr<PickerTool> m_picker;
    std::unique_ptr<CropTool> m_crop;
    std::unique_ptr<SpotTool> m_spots;
    std::unique_ptr<GradientTool> m_gradients;
    std::array<PhotoTool *, 6> m_photo_tools{}; /// in the order of Tool, and the map
    std::unique_ptr<Gallery> m_gallery;
    std::unique_ptr<PhotoData> m_photo_data;
    std::unique_ptr<Dialogs> m_dialogs;
    std::unique_ptr<JobProgress> m_progress;
    std::unique_ptr<ChangeSteps> m_steps;
    std::unique_ptr<IdleThumbnails> m_idle_thumbnails;
    std::unique_ptr<Shared> m_shared;
    std::vector<std::unique_ptr<Part>> m_parts;
    LayoutTasks * m_layouts = nullptr; /// this and the next ones are parts
    PanelTasks * m_panel = nullptr;
    MarkTasks * m_marks = nullptr;
    GroupTasks * m_groups = nullptr;
    TouchGallery * m_touch_gallery = nullptr;
    FilterTasks * m_filters = nullptr;
    ExportDialog * m_export = nullptr;
    FileTasks * m_files = nullptr;
    WindowPlace m_place;
    ImportDialog * m_import = nullptr;
    ReportTasks * m_report = nullptr;
    LargeView * m_large = nullptr;
    SideBySideView * m_side_by_side = nullptr;
    std::optional<double> m_waiting_since;
    std::unique_ptr<PictureFlow> m_flow;
    std::unique_ptr<RestingPhoto> m_resting_photo;
    std::shared_ptr<ReadAhead> m_read_ahead; /// also of the renderer
    std::unique_ptr<NextPhoto> m_next_photo;

    bool m_in_gallery = true;
    bool m_show_opened = false; /// the editor appears with the photo that is being opened
    uint64_t m_path_number = 0;
    uint64_t m_paths_done = 0;

    View m_view;
    PhotoCounts m_counts;
    OverviewMap m_map{m_view, [this] { m_reasons.add(DrawReason::Zoom); }};
    uint64_t m_view_photo = 0;
    std::optional<model::Point> m_panning;
    struct ZoomFrame
    {
        model::Point canvas_corner;
        model::Point start;
        model::Point end;
    };
    std::optional<ZoomFrame> m_zoom_frame;
    DriveThreads m_drives;
    bool m_marks_clipping = false;
    Tool m_tool = Tool::None;
    std::optional<model::Point> m_pick; /// the pressed point of a tool that takes clicks, until the pointer moves away from it
    bool m_hides_bars = false;
    bool m_was_large = false; /// before the editor was opened
    bool m_is_large_open = false; /// in the last frame
    const Layout * m_used_layout = nullptr;
    double m_pressed_at = 0.0; /// by a finger or the mouse, in milliseconds
    std::optional<model::Point> m_swipe_start;
    std::string m_help;
    std::string m_slider; /// that the pointer moves, or empty
    LabelTimer m_label;
    std::unique_ptr<TouchInput> m_touch;
    /// The dialog answers from another thread, perhaps after the end of the window.
    std::shared_ptr<std::atomic<bool>> m_dialog_open = std::make_shared<std::atomic<bool>>(false);
    std::optional<model::Size> m_image_size;
    float m_image_scale = 1.0f;

    DrawReasons m_reasons;
    std::string m_frame_reasons;
    SaveState m_shown_save_state = SaveState::NoEdits;
    bool m_prepared = false;
    bool m_drawing = false;
    double m_hold_until = 0.0;
    double m_last_frame = 0.0;
    int m_frames = 0;
    double m_first_frame = 0.0;
    bool m_running = true;
};
}
