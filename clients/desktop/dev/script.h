#pragma once

#include <functional>
#include <string>
#include <vector>
#include "app/application.h"
#include "dev/preview_renderer.h"

namespace desktop::dev
{
/// Uses the window like a person, with its own input events. The real mouse and keyboard are not touched.
class Script
{
public:
    static constexpr uint32_t DEVICE = 0xBEEF; /// for StartOptions::only_input_from

    explicit Script(Application & application);

    /// False when it takes longer than the limit.
    bool waitUntil(const std::function<bool()> & reached, double limit_ms = 10000.0);
    bool settle();
    /// Also waits for the edits to be saved, which draws the window once more.
    bool rest();
    void runFor(double milliseconds);

    void move(model::Point point, bool pressed = false);
    void press(model::Point point);
    void release(model::Point point);
    void click(model::Point point, SDL_Keymod modifiers = SDL_KMOD_NONE);
    void startDrag(model::Point from, model::Point to, SDL_Keymod modifiers = SDL_KMOD_NONE);
    /// In two steps, with the release.
    void drag(model::Point from, model::Point to);
    void doubleClick(model::Point point);
    void rightClick(model::Point point);
    void wheel(float steps, model::Point point, float to_the_right = 0.0f);
    void key(SDL_Keycode key, SDL_Keymod modifiers = SDL_KMOD_NONE);
    void finger(SDL_EventType type, SDL_FingerID finger, model::Point point);
    void keyDown(SDL_Keycode key, SDL_Keymod modifiers = SDL_KMOD_NONE);
    void keyUp(SDL_Keycode key);
    void type(const char * text);
    void savePicture(const std::filesystem::path & jpeg);
    /// With the keys, also when there are tiles above the photos.
    void goToFirstPhoto();

    Rml::Element * find(const std::string & selector);
    Rml::Element * control(const std::string & param);
    /// In the open menu, with the key of its text. Null when it is not there.
    Rml::Element * menuItem(const char * text);
    model::Point middleOf(Rml::Element * element);
    /// Before the pointer is used on it, because the panel can be longer than the window.
    void scrollTo(const std::string & param);
    /// 0 to 1 of the rail.
    model::Point onRail(const std::string & param, float position);
    model::Point onThumb(const std::string & param);
    /// 0 to 1 from the lower left corner.
    model::Point onCurve(float x, float y);
    /// 0 to 1 of the frame of the crop tool, from the upper left corner.
    model::Point onCrop(float x, float y);
    /// 0 to 1 of the image.
    model::Point onPhoto(float x, float y);
    model::Point onWindow(model::Point on_canvas);
    std::string textOf(const std::string & param);
    /// Selects the text of the field and types another one.
    void enter(const std::string & param, const char * text);
private:
    void send(SDL_Event event);

    Application & m_application;
};

/// Each returns the exit code.
/// The test renderer can be null, then the check that needs a slow renderer is left out.
int runChecks(Application & application, Script & script, PreviewRenderer * test_renderer,
    const std::filesystem::path & photos);
/// For a folder that can be changed. It should have a photo with "ősz" in its name and a damaged broken.CR2.
/// Every count-th check, so that parts can run at the same time, each with its own copy of the folder and its own data folder.
struct Part
{
    size_t first = 0;
    size_t count = 1;
};
int runGalleryChecks(Application & application, Script & script, Part part);
/// After a run that crashed, with the same data folder. A photo can be open.
int runReportCheck(Application & application, Script & script);
int runUpdateCheck(Application & application, Script & script, struct UpdateAnswers & answers);
int runBackupCheck(Application & application, Script & script, const std::filesystem::path & folder);
void checkCrop(Application & application, Script & script, class Report & report, const std::filesystem::path & photo,
    const std::filesystem::path & other);
/// Needs an open photo.
void checkSpots(Application & application, Script & script, class Report & report);
void showSpots(Application & application, Script & script, const std::function<void(const std::string &)> & save);
void checkGradients(Application & application, Script & script, class Report & report);
int runGradientChecks(Application & application, Script & script);
void showGradients(Application & application, Script & script, const std::string & name, const std::function<void(const std::string &)> & save);
int measureSpots(Application & application, Script & script);
/// Both need an open photo.
void checkBefore(Application & application, Script & script, class Report & report);
/// Of the histogram, with an open photo.
void checkCounts(Application & application, Script & script, class Report & report);
/// With two fingers and with one that rests. Needs an open photo in a folder that can be changed.
int runTouchChecks(Application & application, Script & script);
int runTouchTour(Application & application, Script & script, const std::filesystem::path & folder, Part part);
void checkMap(Application & application, Script & script, class Report & report);
/// Also with a renderer whose pictures come through main memory.
void checkComparison(Application & application, Script & script, class Report & report);
void showComparison(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save);
int measureComparison(Application & application, Script & script);
/// Needs an open photo and a settings file that is kept between the two runs.
int runPanelCheck(Application & application, Script & script, bool was_restarted);
void checkHistory(Application & application, Script & script, class Report & report);
void checkPresets(Application & application, Script & script, class Report & report);
void checkExplorer(Application & application, Script & script, class Report & report);
/// Puts one file of a few bytes into the recycle bin.
void checkFiles(Application & application, Script & script, class Report & report);
/// The folder is made for it. It has photos of two cameras if there is one.
void checkSelection(Application & application, Script & script, class Report & report);
void showSelection(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save);
/// Makes a folder of its own.
/// Only reads. Shows how long a folder takes with a new or an old catalogue.
int measureCatalogue(Application & application, Script & script, const std::filesystem::path & folder);
/// Only reads. How long its tiles take, and a stop while everything inside is read.
int measureFolder(Application & application, Script & script, const std::filesystem::path & folder);
void checkFilterBar(Application & application, Script & script, class Report & report);
void checkJpegPhotos(Application & application, Script & script, class Report & report);
void showJpeg(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save);
/// The subfolders in the gallery. Makes a folder of its own.
void checkTiles(Application & application, Script & script, class Report & report);
void checkMarks(Application & application, Script & script, class Report & report);
void checkExport(Application & application, Script & script, class Report & report, const std::filesystem::path & photo);
void checkGalleryExport(Application & application, Script & script, class Report & report);
void showExport(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save);
/// With a simulated camera.
void checkImport(Application & application, Script & script, class Report & report);
void showImport(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save);
void showFileDialogs(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save);
void checkSettings(Application & application, Script & script, class Report & report);
/// Chooses the chip with this in its name in the settings. The next run with the same settings file checks that it is used.
int runGraphicsChipCheck(Application & application, Script & script, const std::string & wanted);
void showSettings(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save);
/// Learns a look from the photos of the folder and deletes it.
void checkLooks(Application & application, Script & script, class Report & report);
/// Needs an open photo in a folder with enough others.
void showLooks(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save);
/// Needs beside the folder of the open photo the folders "refused" and "unusable", with photos that lead to these pages. Makes
/// the folder "copies" there.
void showLookProblems(Application & application, Script & script, const std::string & name, const std::filesystem::path & scene,
    const std::function<void(const std::string &)> & save);
/// For a folder with some hundred photos.
int runScrollCheck(Application & application, Script & script, bool prepares);
/// Compares pictures with and without the conversion, measures both, and shows what is known about the real screen. The window
/// must have been started with the given screen, which can change. The folder gets the pictures.
int runScreenColourCheck(Application & application, Script & script, ScreenColours & screen, const std::filesystem::path & folder);
int runMeasurements(Application & application, Script & script);
/// Only the slider, in a few seconds.
int measureSlider(Application & application, Script & script);
/// Goes to the next photos, then waits in the gallery for more than two minutes. For a photo in a folder with ten. With a
/// folder it only opens the first photo.
int measureBrowsing(Application & application, Script & script);
/// Eight photos forward and back, then quick keys and 20 s at rest. For the first photo in a folder with ten.
int measureNextPhoto(Application & application, Script & script);
void checkLargeView(Application & application, Script & script, class Report & report);
/// The headings in the gallery. Makes a folder of its own.
void checkDays(Application & application, Script & script, class Report & report);
/// Closed and open groups, and which photos each action changes. Needs photos of two times. Makes a folder of its own and puts a small JPEG into
/// the recycle bin.
void checkBursts(Application & application, Script & script, class Report & report);
/// For a folder with a burst. Only reads.
void showBursts(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save);
/// Above all that nothing there reaches a file or another photo than the active one. Makes a folder of its own.
void checkSideBySide(Application & application, Script & script, class Report & report);
/// Two photos of the same shape, then a portrait beside a landscape, when the folder has them. Only reads.
void showSideBySide(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save);
/// Zooming and dragging the first two photos of the folder, and the graphics memory. Only reads.
int measureSideBySide(Application & application, Script & script);
/// Renames photos in the large view and puts four files of a few bytes into the recycle bin.
void checkLargeFiles(Application & application, Script & script, class Report & report);
/// Opening the large view and going to the next photo. For a folder with some photos that have no edits. Only reads.
int measureLargeView(Application & application, Script & script);
/// The largest preview in two photos of each subfolder: its size, and the time to read and decode it. Needs no window.
int measurePreviews(const std::filesystem::path & folder);
/// All photos of the folder, so it should have only a few.
void showLargeView(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save);
using ShowPart = void (*)(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save);
int runScreenshots(Application & application, Script & script, const std::filesystem::path & folder, ShowPart only = nullptr);
/// For the user manual, from the photos that tools/manual_pictures.py prepares.
int takeManualPictures(Application & application, Script & script, const std::filesystem::path & folder);
/// For the public page, from photos of the author.
int takePagePictures(Application & application, Script & script, const std::filesystem::path & folder);
}
