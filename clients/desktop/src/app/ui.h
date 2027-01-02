#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi_Platform_SDL.h>
#include <model/error.h>
#include <model/image.h>
#include "app/crop_element.h"
#include "app/curve_element.h"
#include "app/element_pointer.h"
#include "app/gallery_view.h"
#include "app/histogram_element.h"
#include "app/map_view.h"
#include "app/photo_element.h"
#include "app/resources.h"
#include "app/spot_element.h"
#include <app/gradient_element.h>
#include "logic/actions.h"
#include "logic/popup.h"
#include "logic/texts.h"
#include "logic/window_content.h"
#include "system/title_bar.h"

namespace desktop
{
struct Layout;

/// What the user does with the elements of the window.
class UiEvents
{
public:
    virtual void act(Action action) = 0;
    /// The pointer and half the thumb are shares of the rail.
    virtual void pressSlider(const std::string & param, float pointer, float half_thumb) = 0;
    virtual void resetControl(const std::string & param) = 0;
    virtual void choose(const std::string & param, const std::string & choice) = 0;
    /// The drop-down list of a button: the name of a setting, or a name that one of the parts knows.
    virtual void openList(const std::string & name, Rml::Element & button) = 0;
    /// Opens an explanation or closes it.
    virtual void toggleHelp(const std::string & topic) = 0;
    /// Folds a section of the panel or opens it.
    virtual void toggleSection(const std::string & id) = 0;
    /// For a layout that shows one section at a time. A second call closes it.
    virtual void openGroup(const std::string & id) = 0;
    virtual void resetGroup(const std::string & id) = 0;
    virtual void chooseCurveBackground(const std::string & name) = 0;
    virtual void enterText(const std::string & param, const std::string & text) = 0;
    virtual void stepByKey(const std::string & param, int direction) = 0;
    virtual void finishKeys() = 0;
    virtual void resizeSpot(int steps) = 0;
    virtual void pressCurve(const CurvePointer & pointer) = 0;
    virtual void doubleClickCurve() = 0;
    /// Up is positive.
    virtual void stepCurveByKey(int right, int up) = 0;
    virtual void selectCurvePoint(int step) = 0;
    virtual void removeCurvePoint() = 0;
    /// Pixels in the area of the photo.
    virtual void pressPhoto(model::Point point) = 0;
    virtual void doubleClickPhoto(model::Point point) = 0;
    /// The line between the photo before its edits and with them.
    virtual void pressCompareLine(model::Point point) = 0;
    virtual void centreCompareLine() = 0;
    virtual void chooseCropRatio(const std::string & name) = 0;
    virtual void turnWheel(float steps, model::Point point) = 0;
    /// The index of the gallery.
    virtual void clickPhoto(int photo, PhotoClick click) = 0;
    virtual void clickTile(int tile, PhotoClick click) = 0;
    virtual void clickDay(const PhotoDay & day, bool adds) = 0;
    /// 1 to 5, on the photo of the gallery or on the open one.
    virtual void clickStar(int photo, int star) = 0;
    virtual void clickStar(int star) = 0;
    virtual void tapStar(int star) = 0;
    virtual void tapFlag(Action action) = 0;
    virtual void clickFilmstrip(float x) = 0;
    virtual void pressFilmstrip(float x) = 0;
    virtual void turnWheelOnFilmstrip(float steps) = 0;
    virtual void setFilmHeight(float height) = 0;
    /// These two get pixels of the window.
    virtual void pressLarge(model::Point point) = 0;
    virtual void turnWheelOnLarge(float steps, model::Point point) = 0;
    virtual void clickFilterStar(int star) = 0;
    virtual void sortBy(const std::string & order) = 0;
    virtual void clickGroup(int photo, GroupClick click) = 0;
    /// On a button of one of the photos side by side, at this place from left to right.
    virtual void clickBeside(const std::string & name, const Rml::Element & button, float x) = 0;
    virtual void search(const std::string & text) = 0;
    /// Enter or the down arrow in the search field.
    virtual void leaveSearch() = 0;
protected:
    ~UiEvents() = default;
};

/// The elements of the window. It is the only class that knows the RML files. There can be only one at a time.
class Ui
{
public:
    static model::Result<std::unique_ptr<Ui>> create(SDL_Window * window, gpu::UiRenderer & renderer,
        const gpu::UiTexture & picture, const gpu::UiTexture & picture_before, const gpu::UiTexture & picture_map,
        gpu::ThumbnailAtlas & thumbnails, const Texts & texts, const Layout & layout, UiEvents & events);
    ~Ui();
    Ui(const Ui &) = delete;
    Ui & operator=(const Ui &) = delete;

    /// Reads the files again, for another language. All elements are replaced. The gallery keeps its place, everything else
    /// must be shown again. Not for calls from UiEvents. False when nothing has changed because of a problem.
    bool reload(const Layout & layout);

    Rml::Context & context();
    void setSize(model::Size size, float scale);
    void show(const WindowContent & content);
    void update();

    /// The control under the pointer that has a label, or null. Only to compare.
    const void * labelledControl() const;
    /// Shows the label of the control under the pointer.
    void showLabel();
    void hideLabel();

    GalleryView & gallery();
    MapView & map();
    Rml::ElementDocument & document();
    const Texts & texts() const;
    void focusSearch();

    /// In pixels, from the body of the layout in dp, or else the usual one.
    float length(const char * name, float usual) const;
    model::Size canvasSize() const;
    model::Point canvasPoint(float x, float y) const;
    void showHistogram(const std::optional<HistogramShape> & shape);
    void showCurve(std::vector<float> line);
    void showTones(const std::optional<HistogramLine> & before, const std::optional<HistogramLine> & after);
    /// At least a part of it has not been scrolled away, folded or hidden.
    bool isCurveVisible() const;
    /// The section whose title has this element, or empty.
    std::string sectionOfTitle(Rml::Element * element) const;
    CurvePointer pointerOnCurve(float x, float y) const;
    void placePicture(PictureOutline outline);
    void placeBehind(PictureOutline outline);
    struct Split
    {
        PixelRect photo; /// its visible part
        float line = 0.0f;
        bool is_dragged = false;

        bool operator==(const Split &) const = default;
    };
    /// Nothing: the photo has only one side.
    void splitPicture(const std::optional<Split> & split);
    void showCrop(const PixelRect & frame, bool with_grid);
    /// While the pointer is on the photo. Null changes nothing.
    void showToolCursor(const char * cursor);
    void showSpots(std::vector<SpotMark> marks);
    void showGradients(std::vector<GradientMark> marks);
    /// In pixels of the window.
    void showZoomFrame(const std::optional<PixelRect> & frame);
    /// Of the slider that was pressed last.
    float pointerOnSlider(model::Point point);
    system::TitleBar::Area titleBarArea(int x, int y) const;

    bool isTyping() const;
    bool isOnCurve() const; /// the keyboard
    bool isInHelp() const; /// the pointer
    /// The keyboard was used to go to a button, so Enter belongs to it.
    bool isOnButton() const;
    /// Brings back the value when the text was changed but not entered. False when there was nothing to do.
    bool dropTypedText();
    /// Changed text is entered.
    void leaveTextField();
    /// Before the controls below the tools are replaced. Afterwards none of them has the keyboard.
    void leavePanel();
    void editText(const SDL_TextEditingEvent & event);

    /// Problems in the RML and RCSS files.
    int warnings() const;
private:
    class SystemInterface final : public SystemInterface_SDL
    {
    public:
        using SystemInterface_SDL::SystemInterface_SDL;
        ~SystemInterface() override;
        void SetMouseCursor(const Rml::String & name) override;
        bool LogMessage(Rml::Log::Type type, const Rml::String & message) override;

        int warnings = 0;
    private:
        std::map<std::string, SDL_Cursor *> m_cursors; /// that the class below does not know
    };

    Ui(SDL_Window * window, const gpu::UiTexture & picture, const gpu::UiTexture & picture_before,
        const gpu::UiTexture & picture_map, gpu::ThumbnailAtlas & thumbnails, const Texts & texts, const Layout & layout,
        UiEvents & events);
    model::Result<void> start(gpu::UiRenderer & renderer);
    bool loadFonts();
    bool createModel();
    bool loadDocument();
    bool findElements(Rml::ElementDocument & document);
    void bindEvents(Rml::DataModelConstructor & constructor);
    void pressCurveKey(Rml::Event & event);
    void press(Rml::Event & event, const std::string & param);
    void refreshTextFields();
    void placeHelp();
    void placeLabel();
    void placeSliderValue();
    void place(Rml::Element * popup, Rml::Element * control, PopupSide side, float gap);
    Rml::Element * findLabelled() const;
    Rml::Element * textField() const;

    SDL_Window * m_window;
    const gpu::UiTexture & m_picture;
    const gpu::UiTexture & m_picture_before;
    const gpu::UiTexture & m_picture_map;
    gpu::ThumbnailAtlas & m_thumbnails;
    const Texts & m_texts;
    const Layout * m_layout;
    UiEvents & m_events;
    ProgramFiles m_files;
    SystemInterface m_system;
    TextInputMethodEditor_SDL m_text_input;
    std::vector<std::string> m_fonts; /// RmlUi reads them until the end
    bool m_started = false;

    Rml::Context * m_context = nullptr;
    Rml::ElementDocument * m_document = nullptr;
    PhotoElement * m_photo = nullptr;
    PhotoElement * m_behind = nullptr;
    HistogramElement * m_histogram = nullptr;
    CurveElement * m_curve = nullptr;
    CropElement * m_crop = nullptr;
    SpotElement * m_spots = nullptr;
    GradientElement * m_gradients = nullptr;
    Rml::Element * m_canvas = nullptr;
    std::optional<Split> m_split;
    Rml::Element * m_label = nullptr;
    ElementPointer m_labelled; /// empty while no label is shown
    std::unique_ptr<GalleryView> m_gallery;
    std::unique_ptr<MapView> m_map;
    Rml::DataModelHandle m_model;
    WindowContent m_content;
    float m_rail_start = 0.0f;
    float m_rail_width = 1.0f;
    float m_rail_top = 0.0f;
    model::Point m_on_slider; /// the pointer
};
}
