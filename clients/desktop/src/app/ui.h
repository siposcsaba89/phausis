#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi_Platform_SDL.h>
#include <model/error.h>
#include <model/image.h>
#include "app/gallery_view.h"
#include "app/histogram_element.h"
#include "app/photo_element.h"
#include "app/resources.h"
#include "logic/window_content.h"
#include "system/title_bar.h"

namespace desktop
{
/// What the user does with the elements of the window.
class UiEvents
{
public:
    virtual void act(UiAction action) = 0;
    /// The pointer and half the thumb are shares of the rail.
    virtual void pressSlider(const std::string & param, float pointer, float half_thumb) = 0;
    virtual void resetControl(const std::string & param) = 0;
    virtual void choose(const std::string & param, const std::string & choice) = 0;
    /// Opens the menu of a setting or closes it.
    virtual void toggleMenu(const std::string & param) = 0;
    virtual void enterText(const std::string & param, const std::string & text) = 0;
    virtual void stepByKey(const std::string & param, int direction) = 0;
    virtual void finishKeys() = 0;
    /// Pixels in the area of the photo.
    virtual void pressPhoto(model::Point point) = 0;
    virtual void doubleClickPhoto(model::Point point) = 0;
    virtual void turnWheel(float steps, model::Point point) = 0;
    /// The index of the gallery.
    virtual void openPhoto(int photo) = 0;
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
        const gpu::UiTexture & picture, gpu::ThumbnailAtlas & thumbnails, UiEvents & events);
    ~Ui();
    Ui(const Ui &) = delete;
    Ui & operator=(const Ui &) = delete;

    Rml::Context & context();
    void setSize(model::Size size, float scale);
    void show(const WindowContent & content);
    void update();

    GalleryView & gallery();
    void focusSearch();

    model::Size canvasSize() const;
    model::Point canvasPoint(float x, float y) const;
    void showHistogram(const std::optional<HistogramShape> & shape);
    void placePicture(std::optional<PixelRect> place);
    /// Of the slider that was pressed last.
    float pointerOnSlider(float x) const;
    system::TitleBar::Area titleBarArea(int x, int y) const;

    bool isTyping() const;
    bool isInMenu() const; /// the pointer
    /// The keyboard was used to go to a button, so Enter belongs to it.
    bool isOnButton() const;
    /// Brings back the value when the text was changed but not entered. False when there was nothing to do.
    bool dropTypedText();
    /// Changed text is entered.
    void leaveTextField();
    void editText(const SDL_TextEditingEvent & event);

    /// Problems in the RML and RCSS files.
    int warnings() const;
private:
    class SystemInterface final : public SystemInterface_SDL
    {
    public:
        using SystemInterface_SDL::SystemInterface_SDL;
        bool LogMessage(Rml::Log::Type type, const Rml::String & message) override;

        int warnings = 0;
    };

    Ui(SDL_Window * window, UiEvents & events);
    model::Result<void> start(gpu::UiRenderer & renderer, const gpu::UiTexture & picture,
        gpu::ThumbnailAtlas & thumbnails);
    bool loadFonts();
    bool createModel();
    bool findElements(const gpu::UiTexture & picture, gpu::ThumbnailAtlas & thumbnails);
    void bindEvents(Rml::DataModelConstructor & constructor);
    void press(Rml::Event & event, const std::string & param);
    void refreshTextFields();
    Rml::Element * textField() const;

    SDL_Window * m_window;
    UiEvents & m_events;
    ProgramFiles m_files;
    SystemInterface m_system;
    TextInputMethodEditor_SDL m_text_input;
    std::vector<std::string> m_fonts; /// RmlUi reads them until the end
    bool m_started = false;

    Rml::Context * m_context = nullptr;
    Rml::ElementDocument * m_document = nullptr;
    PhotoElement * m_photo = nullptr;
    HistogramElement * m_histogram = nullptr;
    std::unique_ptr<GalleryView> m_gallery;
    Rml::DataModelHandle m_model;
    WindowContent m_content;
    float m_rail_start = 0.0f;
    float m_rail_width = 1.0f;
};
}
