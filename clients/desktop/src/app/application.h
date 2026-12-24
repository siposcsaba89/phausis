#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <SDL3/SDL.h>
#include <common/program.h>
#include <common/settings.h>
#include <core/workspace.h>
#include "app/comparison.h"
#include "app/dialogs.h"
#include "app/explorer.h"
#include "app/export_dialog.h"
#include "app/file_tasks.h"
#include "app/import_dialog.h"
#include "app/job_progress.h"
#include "app/main_loop.h"
#include "app/filter_tasks.h"
#include "app/mark_tasks.h"
#include "app/sharpness_tasks.h"
#include "app/jpeg_pictures.h"
#include "app/picture_source.h"
#include "app/preset_tasks.h"
#include "app/rename_dialog.h"
#include "app/settings_tasks.h"
#include "app/tone_source.h"
#include "app/ui.h"
#include "gpu/graphics.h"
#include "logic/actions.h"
#include "logic/crop_tool.h"
#include "logic/curve_tool.h"
#include "logic/draw_reasons.h"
#include "logic/editor.h"
#include "logic/gallery.h"
#include "logic/label_timer.h"
#include "logic/photo_data.h"
#include "logic/picture_place.h"
#include "logic/picture_requests.h"
#include "logic/view.h"
#include "logic/window_content.h"
#include "system/title_bar.h"

namespace desktop
{
struct StartOptions
{
    std::optional<std::filesystem::path> path; /// a photo or a folder
    std::optional<std::filesystem::path> thumbnail_cache; /// instead of the one of the user
    std::optional<std::filesystem::path> catalogue;
    std::optional<std::filesystem::path> settings_file; /// also instead of the one of the user
    std::string language; /// a code such as hu. Empty: the choice of the user
    bool native_title_bar = false;
    bool log_frames = false; /// names the reason of each frame
    gpu::GraphicsOptions graphics;

    model::Size window; /// empty for a size that fits the screen
    float scale = 0.0f; /// 0 for the one of the screen
    bool hidden = false;
    bool focus = true;
    std::shared_ptr<core::ImportPlaces> places; /// instead of the cameras and cards of this computer
    std::string badge; /// always visible over the photo
    /// Input from other devices is ignored, so a script can run while somebody uses the computer.
    std::optional<uint32_t> only_input_from;
};

/// The renderer can use Graphics::display().
using CreateRenderer = std::function<std::shared_ptr<model::Renderer>(gpu::Graphics &)>;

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

    SDL_Window * window() const;
    Ui & ui();
    const Texts & texts() const;
    Editor & editor();
    CurveTool & curve();
    CropTool & crop();
    const Comparison & comparison() const;
    Gallery & gallery();
    Explorer & explorer();
    FileTasks & files();
    ExportDialog & exporting();
    ImportDialog & importing();
    core::Workspace & workspace();
    Dialogs & dialogs();
    bool isInGallery() const;
    Tool tool() const;
    const View & view() const;
    gpu::Graphics & graphics();
    const Actions & actions() const;
    const DrawReasons & reasons() const;
    int framesDrawn() const;
    /// Of the picture on the screen.
    uint64_t shownPicture() const;
    uint64_t requestedPicture() const;
    double firstFrameTime() const; /// milliseconds since the start of the program
    double firstPictureTime() const;
private:
    struct WindowCloser
    {
        void operator()(SDL_Window * window) const { SDL_DestroyWindow(window); }
    };
    struct ShownPicture
    {
        uint64_t number = 0;
        uint64_t photo_number = 0;
        color::Geometry geometry; /// of the image
        std::optional<model::Rect> region; /// empty without a picture
    };

    struct Before
    {
        std::shared_ptr<const model::EditState> state;
        uint64_t revision = 0; /// of the document
    };

    Application(StartOptions options, CreateRenderer create_renderer);
    model::Result<void> start();
    bool createWindow();
    void startCore(common::DataLock lock);

    void act(Action action) override;
    void pressSlider(const std::string & param, float pointer, float half_thumb) override;
    void resetControl(const std::string & param) override;
    void choose(const std::string & param, const std::string & choice) override;
    void openList(const std::string & name, Rml::Element & button) override;
    void toggleHelp(const std::string & topic) override;
    void toggleSection(const std::string & id) override;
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
    void pressCrop(model::Point point) override;
    void chooseCropRatio(const std::string & name) override;
    void turnWheel(float steps, model::Point point) override;
    void clickPhoto(int photo, PhotoClick click) override;
    void clickStar(int photo, int star) override;
    void clickStar(int star) override;
    void clickFilterStar(int star) override;
    void search(const std::string & text) override;
    void leaveSearch() override;

    static bool SDLCALL watchResize(void * self, SDL_Event * event);
    void handle(SDL_Event & event);
    bool isIgnored(const SDL_Event & event) const;
    void handleKey(SDL_Event & event);
    void handleMotion(SDL_Event & event);
    std::optional<Action> actionFor(const SDL_KeyboardEvent & event) const;
    void addActions();
    void undo();
    void redo();
    void zoomTo(double zoom);
    void openPhoto(int photo);
    void openNeighbour(int step);
    void openFolder(const std::filesystem::path & folder);
    /// Does nothing when it is shown already.
    void showFolder(const std::filesystem::path & folder);
    void openLastFolder();
    void updatePhotoData();
    void sortBy(SortBy by);
    void cancel();
    void closePopups();
    /// Before controls disappear.
    void leaveControls();
    void hideLabel();
    std::filesystem::path settingsFile() const;
    common::EditorSettings editorSettings() const;
    void saveEditorSettings();
    /// Of the choice of the user, or of the system.
    std::string language() const;
    /// Empty for the language of the system.
    void chooseLanguage(const std::string & code);
    void changeLanguage();
    void toggleMaximised();
    void choosePath(bool folder);
    void startFileTasks();
    void startExportDialog();
    void startRenameDialog();
    void startImportDialog();
    void importPhotos();
    /// Asks with the dialog of the system.
    void askFolder(const std::filesystem::path & start, std::function<void(std::filesystem::path)> chosen);
    /// Keeps what is not finished, also an open crop. False while the pointer still changes something.
    bool finishEdits();
    void exportPhotos(const FileTasks::Photos & photos);
    void changeSettings(SettingsAction action, const FileTasks::Photos & photos);
    void markPhotos(const FileTasks::Photos & photos, const core::MarkPatch & patch);
    /// The flag, or none when the open photo has it already.
    void toggleFlag(core::Flag flag);
    /// Of the open photo, or of the current one in the gallery.
    core::Flag shownFlag() const;
    void openContextMenu(const SDL_MouseButtonEvent & event);
    /// The open photo was moved or removed and the next document is being read, so the old picture stays for a moment.
    bool isWaitingForPhoto();
    void stopPointer();
    /// Without a photo that can be changed there is only Tool::None. Leaving the crop tool commits the crop.
    void setTool(Tool tool, bool keep_crop = true);
    void leaveCrop();
    void turn(int quarters);
    void pickWhiteBalance(model::Point point);

    bool isPaused() const;
    bool isMoving() const;
    model::Size windowPixels() const;
    float windowScale() const;
    void refreshSize();
    WindowContent content() const;
    /// Brings the elements up to date and asks for the picture.
    void prepare();
    void paint();
    void drawNow();
    void requestPicture();
    /// While the photo is compared. The request is for the edited side.
    void requestPair(const core::Document & document, model::RenderRequest edited);
    void requestJpeg(const core::Document & document);
    /// Of the picture, not of the controls.
    std::shared_ptr<const model::EditState> pictureState() const;
    /// The photo as it was at first, with the crop it has now. Null without a photo.
    std::shared_ptr<const model::EditState> stateBefore() const;
    /// The editor shows a JPEG.
    bool isOnlyShown() const;
    /// It looks different without its edits.
    bool isEdited() const;
    void toggleBefore();
    /// Every change goes back to the photo with its edits.
    void updateBefore();
    /// Ends also when the photo is not shown any more or a tool starts. Edits do not end it.
    void toggleComparison();
    void stopComparison();
    void requestTones();
    bool hasNewPicture();
    void takePicture();
    void takePair();
    /// False when it cannot be shown.
    bool showPicture(FinishedPicture & picture, gpu::PictureSide side);
    void placePicture();
    PictureOutline pictureOutline() const;
    void takeTones();
    void showTones();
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
    std::string m_chosen_language; /// empty: the one of the system
    bool m_language_is_outdated = false;
    std::unique_ptr<Ui> m_ui;
    Actions m_actions;

    std::unique_ptr<common::Program> m_program;
    core::Workspace * m_workspace = nullptr; /// of the program
    std::unique_ptr<Editor> m_editor;
    std::unique_ptr<Explorer> m_explorer;
    std::unique_ptr<CurveTool> m_curve;
    std::unique_ptr<CropTool> m_crop;
    common::EditorSettings m_saved_settings;
    std::vector<std::string> m_folded; /// also names that only another version knows
    std::unique_ptr<Gallery> m_gallery;
    std::unique_ptr<PhotoData> m_photo_data;
    std::unique_ptr<Dialogs> m_dialogs;
    std::unique_ptr<JobProgress> m_progress;
    std::unique_ptr<ChangeSteps> m_steps;
    std::unique_ptr<SettingsTasks> m_settings;
    std::unique_ptr<PresetTasks> m_presets;
    std::unique_ptr<MarkTasks> m_marks;
    std::unique_ptr<FilterTasks> m_filters;
    std::unique_ptr<SharpnessTasks> m_sharpness;
    std::unique_ptr<FileTasks> m_files;
    std::unique_ptr<ExportDialog> m_export;
    std::unique_ptr<RenameDialog> m_rename;
    std::unique_ptr<ImportDialog> m_import;
    std::optional<double> m_waiting_since;
    std::unique_ptr<PictureSource> m_pictures;
    std::unique_ptr<JpegPictures> m_jpegs;
    std::unique_ptr<ToneSource> m_tones;

    bool m_in_gallery = true;
    bool m_show_opened = false; /// the editor appears with the photo that is being opened
    uint64_t m_path_number = 0;
    uint64_t m_paths_done = 0;

    View m_view;
    uint64_t m_view_photo = 0;
    std::optional<model::Point> m_panning;
    PictureRequests m_requests;
    PictureRequest m_asked; /// the last one
    DriveThreads m_drives;
    ShownPicture m_shown;
    std::optional<Before> m_before; /// while the photo is shown without its edits
    bool m_before_toggled = false;
    std::optional<FinishedPicture> m_on_screen; /// only an image of the graphics chip
    std::optional<FinishedPicture> m_kept; /// the other one of before and after, so switching calculates nothing
    std::unique_ptr<Comparison> m_comparison;
    bool m_pair_is_outdated = false; /// another one is needed as soon as the last one is there
    std::optional<FinishedPicture> m_late_picture; /// from the end of a comparison
    uint64_t m_told_detail_skipped = 0; /// the last photo with this notice
    color::Geometry m_image_geometry; /// of the image that belongs into the view
    std::optional<ImageView> m_crop_view; /// while the crop tool is open
    model::Size m_crop_picture;
    std::optional<model::RenderStatistics> m_statistics; /// of the picture on the screen
    bool m_fringes_missing = false; /// it has its fringes, although they should be corrected
    bool m_marks_clipping = false;
    Tool m_tool = Tool::None;
    std::optional<model::Point> m_pick; /// the pressed point, until the pointer moves away from it
    std::string m_help;
    LabelTimer m_label;
    std::optional<HistogramLine> m_curve_inputs;
    /// The dialog answers from another thread, perhaps after the end of the window.
    std::shared_ptr<std::atomic<bool>> m_dialog_open = std::make_shared<std::atomic<bool>>(false);
    std::optional<model::Size> m_image_size;
    float m_image_scale = 1.0f;

    DrawReasons m_reasons;
    std::string m_frame_reasons;
    bool m_prepared = false;
    bool m_drawing = false;
    double m_hold_until = 0.0;
    double m_last_frame = 0.0;
    int m_frames = 0;
    double m_first_frame = 0.0;
    double m_first_picture = 0.0;
    bool m_running = true;
};
}
