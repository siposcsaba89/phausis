#include "app/ui.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <RmlUi/Core.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <log/log.h>
#include "app/icon_element.h"
#include "app/stars_element.h"
#include <logic/insertions.h>
#include <logic/layout.h>
#include "logic/photo_formats.h"
#include "system/system.h"

namespace desktop
{
namespace
{
constexpr const char * SHOWN = "shown"; /// the text a field got from us
constexpr const char * PARAM = "param";
constexpr const char * TOPIC = "topic"; /// of a help button and of its text
constexpr const char * SECTION = "section";
constexpr const char * GRABS_ANYWHERE = "grabs_anywhere"; /// a slider that never jumps to the pointer
constexpr const char * TIP = "tip"; /// the class of the hidden text for the label of a control

constexpr const char * ON = "on_"; /// before the name of an action, for its button
constexpr const char * ENABLED = "enabled_";

constexpr float HELP_GAP = 10.0f; /// dp
constexpr float LABEL_GAP = 6.0f;
constexpr float SIDE_GAP = 12.0f; /// between the names of the sides, the photo and the line

std::string firstText(const Rml::VariantList & arguments, size_t index = 0)
{
    return index < arguments.size() ? arguments[index].Get<Rml::String>() : std::string();
}

/// Their widths in dp, for a layout with buttons for them.
constexpr std::pair<const char *, float> PICTURE_SIZES[] = {{"small", 170.0f}, {"medium", 222.0f}, {"large", 330.0f}};

Rml::Vector2f mouseOf(const Rml::Event & event)
{
    return {event.GetParameter("mouse_x", 0.0f), event.GetParameter("mouse_y", 0.0f)};
}

std::string valueOf(Rml::Element * field)
{
    return rmlui_dynamic_cast<Rml::ElementFormControl *>(field)->GetValue();
}

bool isChanged(Rml::Element * field)
{
    return valueOf(field) != field->GetAttribute<Rml::String>(SHOWN, "");
}

void setText(Rml::Element * field, const std::string & text)
{
    field->SetAttribute(SHOWN, text);
    rmlui_dynamic_cast<Rml::ElementFormControl *>(field)->SetValue(text);
}

bool isWithin(Rml::Element * element, const char * selector)
{
    return element && (element->Matches(selector) || element->Closest(selector));
}

void move(Rml::Element * element, model::Point place)
{
    element->SetProperty(Rml::PropertyId::Left, Rml::Property(std::round(place.x), Rml::Unit::PX));
    element->SetProperty(Rml::PropertyId::Top, Rml::Property(std::round(place.y), Rml::Unit::PX));
}

const char * nameOf(ControlKind kind)
{
    switch (kind)
    {
    case ControlKind::Slider: return "slider";
    case ControlKind::Choice: return "choice";
    case ControlKind::Menu: return "menu";
    case ControlKind::Curve: return "curve";
    case ControlKind::Text: break;
    }
    return "text";
}

const char * nameOf(Tool tool)
{
    switch (tool)
    {
    case Tool::None: break;
    case Tool::Picker: return "picker";
    case Tool::Crop: return "crop";
    case Tool::Spots: return "spots";
    case Tool::Gradients: return "gradients";
    }
    return "none";
}
}

bool Ui::SystemInterface::LogMessage(Rml::Log::Type type, const Rml::String & message)
{
    if (type <= Rml::Log::LT_WARNING)
    {
        ++warnings;
        logging::warning("RmlUi: {}", message);
    }
    return true;
}

Ui::SystemInterface::~SystemInterface()
{
    for (const auto & [name, cursor] : m_cursors)
        SDL_DestroyCursor(cursor);
}

void Ui::SystemInterface::SetMouseCursor(const Rml::String & name)
{
    static const std::map<std::string, SDL_SystemCursor> shapes{{"sideways", SDL_SYSTEM_CURSOR_EW_RESIZE},
        {"upright", SDL_SYSTEM_CURSOR_NS_RESIZE}, {"falling", SDL_SYSTEM_CURSOR_NWSE_RESIZE},
        {"rising", SDL_SYSTEM_CURSOR_NESW_RESIZE}};
    const auto shape = shapes.find(name);
    if (shape == shapes.end())
        return SystemInterface_SDL::SetMouseCursor(name);
    SDL_Cursor *& cursor = m_cursors[name];
    if (!cursor)
        cursor = SDL_CreateSystemCursor(shape->second);
    SDL_SetCursor(cursor);
}

model::Result<std::unique_ptr<Ui>> Ui::create(SDL_Window * window, gpu::UiRenderer & renderer,
    const gpu::UiTexture & picture, const gpu::UiTexture & picture_before, const gpu::UiTexture & picture_map,
    gpu::ThumbnailAtlas & thumbnails, const Texts & texts, const Layout & layout, UiEvents & events)
{
    std::unique_ptr<Ui> ui(new Ui(window, picture, picture_before, picture_map, thumbnails, texts, layout, events));
    if (const auto started = ui->start(renderer); !started)
        return std::unexpected(started.error());
    return ui;
}

Ui::Ui(SDL_Window * window, const gpu::UiTexture & picture, const gpu::UiTexture & picture_before,
    const gpu::UiTexture & picture_map, gpu::ThumbnailAtlas & thumbnails, const Texts & texts, const Layout & layout,
    UiEvents & events) :
    m_window(window), m_picture(picture), m_picture_before(picture_before), m_picture_map(picture_map),
    m_thumbnails(thumbnails), m_texts(texts), m_layout(&layout), m_events(events), m_system(window)
{
}

Ui::~Ui()
{
    m_gallery.reset();
    if (m_started)
        Rml::Shutdown();
}

model::Result<void> Ui::start(gpu::UiRenderer & renderer)
{
    const auto failed = [](const char * what) {
        return std::unexpected(model::Error{model::ErrorCode::IoFailure, what});
    };
    Rml::SetSystemInterface(&m_system);
    Rml::SetFileInterface(&m_files);
    Rml::SetRenderInterface(&renderer);
    Rml::SetTextInputHandler(&m_text_input);
    m_started = Rml::Initialise();
    if (!m_started)
        return failed("the user interface did not start");

    static Rml::ElementInstancerGeneric<IconElement> icons;
    static Rml::ElementInstancerGeneric<PhotoElement> photos;
    static Rml::ElementInstancerGeneric<StarsElement> stars;
    Rml::Factory::RegisterElementInstancer("stars", &stars);
    Rml::Factory::RegisterElementInstancer("icon", &icons);
    Rml::Factory::RegisterElementInstancer("photo", &photos);
    static Rml::ElementInstancerGeneric<ThumbnailElement> thumbnail_elements;
    static Rml::ElementInstancerGeneric<HistogramElement> histograms;
    Rml::Factory::RegisterElementInstancer("histogram", &histograms);
    static Rml::ElementInstancerGeneric<CurveElement> curves;
    Rml::Factory::RegisterElementInstancer("curve", &curves);
    static Rml::ElementInstancerGeneric<CropElement> crops;
    Rml::Factory::RegisterElementInstancer("crop", &crops);
    static Rml::ElementInstancerGeneric<SpotElement> spots;
    Rml::Factory::RegisterElementInstancer("spots", &spots);
    static Rml::ElementInstancerGeneric<GradientElement> gradients;
    Rml::Factory::RegisterElementInstancer("gradients", &gradients);
    Rml::Factory::RegisterElementInstancer("thumbnail", &thumbnail_elements);
    if (!loadFonts())
        return failed("the folder \"fonts\" is missing or damaged");

    m_context = Rml::CreateContext("main", {1, 1});
    if (!m_context || !createModel())
        return failed("the user interface did not start");
    if (!loadDocument())
        return failed("the folder \"ui\" is missing or damaged");
    return {};
}

bool Ui::loadDocument()
{
    const std::string file = std::string(m_layout->folder) + "/main.rml";
    std::optional<std::string> rml = readFile(programFolder() / file);
    if (rml)
        rml = insertFiles(std::move(*rml), [](const std::string & part) { return readFile(programFolder() / "ui" / part); });
    Rml::ElementDocument * document = rml ?
        m_context->LoadDocumentFromMemory(m_texts.translateRml(*rml, {{"formats", rawFormatNames()}}), file) : nullptr;
    if (!document)
        return false;
    if (!findElements(*document))
    {
        document->Close();
        return false;
    }
    document->Show(Rml::ModalFlag::None, Rml::FocusFlag::Document);
    m_document = document;
    return true;
}

bool Ui::reload(const Layout & layout)
{
    leaveTextField();
    hideLabel();
    Rml::ElementDocument * old = m_document;
    const Layout * before = std::exchange(m_layout, &layout);
    if (!loadDocument())
    {
        m_layout = before;
        return false;
    }
    old->Close();
    return true;
}

bool Ui::loadFonts()
{
    const auto load = [this](const std::filesystem::path & regular, const std::filesystem::path & semi_bold) {
        std::optional<std::string> regular_data = readFile(regular);
        std::optional<std::string> semi_bold_data = readFile(semi_bold);
        if (!regular_data || !semi_bold_data)
            return false;
        m_fonts = {std::move(*regular_data), std::move(*semi_bold_data)};
        const auto add = [](const std::string & data, int weight, bool fallback) {
            return Rml::LoadFontFace({reinterpret_cast<const Rml::byte *>(data.data()), data.size()}, "ui",
                Rml::Style::FontStyle::Normal, Rml::Style::FontWeight(weight), fallback);
        };
        return add(m_fonts[0], 400, true) && add(m_fonts[1], 600, false);
    };
    const std::filesystem::path shipped = programFolder() / "fonts";
    return load(system::systemFont(400), system::systemFont(600)) ||
        load(shipped / "Inter-Regular.ttf", shipped / "Inter-SemiBold.ttf");
}

bool Ui::createModel()
{
    Rml::DataModelConstructor constructor = m_context->CreateDataModel("window");
    if (!constructor)
        return false;
    constructor.RegisterTransformFunc("rml", [](const Rml::VariantList & arguments) {
        return Rml::Variant(Rml::StringUtilities::EncodeRml(firstText(arguments)));
    });
    constructor.RegisterTransformFunc("text", [this](const Rml::VariantList & arguments) {
        return Rml::Variant(m_texts(firstText(arguments)));
    });
    constructor.RegisterScalar<ControlKind>([](const ControlKind & kind, Rml::Variant & text) {
        text = Rml::String(nameOf(kind));
    });
    constructor.RegisterScalar<Tool>([](const Tool & tool, Rml::Variant & text) { text = Rml::String(nameOf(tool)); });
    if (auto choice = constructor.RegisterStruct<ControlChoice>())
    {
        choice.RegisterMember("name", &ControlChoice::name);
        choice.RegisterMember("label", &ControlChoice::label);
        choice.RegisterMember("chosen", &ControlChoice::chosen);
        choice.RegisterMember("note", &ControlChoice::note);
        choice.RegisterMember("missing", &ControlChoice::missing);
    }
    constructor.RegisterArray<std::vector<ControlChoice>>();
    if (auto control = constructor.RegisterStruct<Control>())
    {
        control.RegisterMember("name", &Control::name);
        control.RegisterMember("label", &Control::label);
        control.RegisterMember("kind", &Control::kind);
        control.RegisterMember("text", &Control::text);
        control.RegisterMember("position", &Control::position);
        control.RegisterMember("fill_start", &Control::fill_start);
        control.RegisterMember("fill_size", &Control::fill_size);
        control.RegisterMember("changed", &Control::changed);
        control.RegisterMember("missing", &Control::missing);
        control.RegisterMember("choices", &Control::choices);
    }
    constructor.RegisterArray<std::vector<Control>>();
    if (auto section = constructor.RegisterStruct<ControlSection>())
    {
        section.RegisterMember("id", &ControlSection::id);
        section.RegisterMember("title", &ControlSection::title);
        section.RegisterMember("folded", &ControlSection::folded);
        section.RegisterMember("changed", &ControlSection::changed);
        section.RegisterMember("has_white_balance", &ControlSection::has_white_balance);
        section.RegisterMember("controls", &ControlSection::controls);
    }
    constructor.RegisterArray<std::vector<ControlSection>>();
    if (auto row = constructor.RegisterStruct<InfoRow>())
    {
        row.RegisterMember("label", &InfoRow::label);
        row.RegisterMember("value", &InfoRow::value);
    }
    constructor.RegisterArray<std::vector<InfoRow>>();

    forEachField([&](const char * name, auto member) { constructor.Bind(name, &(m_content.*member)); });
    for (size_t i = 0; i < m_content.actions.size(); ++i)
    {
        constructor.Bind(ON + std::string(ACTIONS[i].name), &m_content.actions[i].is_on);
        constructor.Bind(ENABLED + std::string(ACTIONS[i].name), &m_content.actions[i].is_enabled);
    }
    constructor.BindFunc("search_text", [this](Rml::Variant & text) { text = m_content.search_text; },
        [this](const Rml::Variant & text) {
            m_content.search_text = text.Get<Rml::String>();
            m_events.search(m_content.search_text);
        });
    constructor.BindFunc("cell_size", [this](Rml::Variant & width) { width = m_gallery ? m_gallery->cellWidth() : 0.0f; },
        [this](const Rml::Variant & width) {
            if (m_gallery)
                m_gallery->setCellWidth(width.Get<float>());
        });
    constructor.BindFunc("film_height", [this](Rml::Variant & height) { height = m_content.film_height; },
        [this](const Rml::Variant & height) { m_events.setFilmHeight(height.Get<float>()); });
    constructor.BindFunc("picture_size", [this](Rml::Variant & name) {
        const float width = m_gallery ? m_gallery->cellWidth() : 0.0f;
        name = Rml::String(std::ranges::min_element(PICTURE_SIZES, {}, [width](const auto & size) { return std::abs(size.second - width); })->first);
    });
    bindEvents(constructor);
    m_model = constructor.GetModelHandle();
    return true;
}

void Ui::bindEvents(Rml::DataModelConstructor & constructor)
{
    using Arguments = Rml::VariantList;
    const auto bind = [&](const char * name, std::function<void(Rml::Event &, const Arguments &)> function) {
        constructor.BindEventCallback(name,
            [function = std::move(function)](Rml::DataModelHandle, Rml::Event & event, const Arguments & arguments) {
                function(event, arguments);
            });
    };
    bind("act", [this](Rml::Event &, const Arguments & arguments) {
        if (const auto action = Action::find(firstText(arguments)))
            m_events.act(*action);
    });
    bind("press", [this](Rml::Event & event, const Arguments & arguments) { press(event, firstText(arguments)); });
    bind("reset", [this](Rml::Event &, const Arguments & arguments) { m_events.resetControl(firstText(arguments)); });
    bind("choose", [this](Rml::Event &, const Arguments & arguments) {
        m_events.choose(firstText(arguments), firstText(arguments, 1));
    });
    bind("open_list", [this](Rml::Event & event, const Arguments & arguments) {
        m_events.openList(firstText(arguments), *event.GetCurrentElement());
    });
    bind("toggle_help", [this](Rml::Event & event, const Arguments &) {
        m_events.toggleHelp(event.GetCurrentElement()->GetAttribute<Rml::String>(TOPIC, ""));
    });
    bind("toggle_section", [this](Rml::Event &, const Arguments & arguments) {
        m_events.toggleSection(firstText(arguments));
    });
    bind("open_group", [this](Rml::Event &, const Arguments & arguments) { m_events.openGroup(firstText(arguments)); });
    bind("reset_group", [this](Rml::Event &, const Arguments & arguments) { m_events.resetGroup(firstText(arguments)); });
    bind("step", [this](Rml::Event &, const Arguments & arguments) {
        m_events.stepByKey(firstText(arguments), arguments.size() > 1 ? arguments[1].Get<int>() : 0);
        m_events.finishKeys();
    });
    bind("resize_spot", [this](Rml::Event &, const Arguments & arguments) {
        m_events.resizeSpot(arguments.empty() ? 0 : arguments[0].Get<int>());
    });
    bind("remove_curve_point", [this](Rml::Event &, const Arguments &) { m_events.removeCurvePoint(); });
    bind("choose_curve_background", [this](Rml::Event &, const Arguments & arguments) {
        m_events.chooseCurveBackground(firstText(arguments));
    });
    bind("leave_text", [this](Rml::Event & event, const Arguments & arguments) {
        m_events.finishKeys();
        Rml::Element * field = event.GetCurrentElement();
        if (!isChanged(field))
            return;
        const std::string text = valueOf(field);
        setText(field, "");
        m_events.enterText(firstText(arguments), text);
    });
    bind("text_key", [this](Rml::Event & event, const Arguments & arguments) {
        const int key = event.GetParameter("key_identifier", 0);
        Rml::Element * field = event.GetCurrentElement();
        if (key == Rml::Input::KI_RETURN || key == Rml::Input::KI_NUMPADENTER)
            field->Blur();
        else if (key == Rml::Input::KI_UP || key == Rml::Input::KI_DOWN)
        {
            if (isChanged(field))
                field->Blur();
            else
                m_events.stepByKey(firstText(arguments), key == Rml::Input::KI_UP ? 1 : -1);
            event.StopPropagation();
        }
    });
    bind("arrow_key_up", [this](Rml::Event & event, const Arguments &) {
        const int key = event.GetParameter("key_identifier", 0);
        if (key == Rml::Input::KI_UP || key == Rml::Input::KI_DOWN || key == Rml::Input::KI_LEFT ||
            key == Rml::Input::KI_RIGHT)
            m_events.finishKeys();
    });
    bind("search_key", [this](Rml::Event & event, const Arguments &) {
        const int key = event.GetParameter("key_identifier", 0);
        if (key != Rml::Input::KI_RETURN && key != Rml::Input::KI_NUMPADENTER && key != Rml::Input::KI_DOWN)
            return;
        event.GetCurrentElement()->Blur();
        m_events.leaveSearch();
        event.StopPropagation();
    });
    bind("click_star", [this](Rml::Event & event, const Arguments &) {
        if (auto * stars = rmlui_dynamic_cast<StarsElement *>(event.GetCurrentElement()); stars && !stars->isSecondClick())
            m_events.clickStar(stars->starAt(mouseOf(event).x));
    });
    bind("toggle_star", [this](Rml::Event &, const Arguments & arguments) {
        if (!arguments.empty())
            m_events.tapStar(arguments[0].Get<int>());
    });
    bind("toggle_flag", [this](Rml::Event &, const Arguments & arguments) {
        m_events.tapFlag(firstText(arguments) == "pick" ? Action("toggle_pick") : Action("toggle_reject"));
    });
    bind("press_beside", [this](Rml::Event & event, const Arguments & arguments) {
        m_events.clickBeside(firstText(arguments), *event.GetCurrentElement(), mouseOf(event).x);
    });
    bind("sort_by", [this](Rml::Event &, const Arguments & arguments) { m_events.sortBy(firstText(arguments)); });
    bind("choose_picture_size", [this](Rml::Event &, const Arguments & arguments) {
        for (const auto & [name, width] : PICTURE_SIZES)
            if (firstText(arguments) == name)
                m_gallery->setCellWidth(width);
        m_model.DirtyVariable("picture_size");
    });
    bind("click_filmstrip", [this, is_second_click = false](Rml::Event & event, const Arguments &) mutable {
        if (event == Rml::EventId::Dblclick)
            is_second_click = true;
        else if (!std::exchange(is_second_click, false))
            m_events.clickFilmstrip(mouseOf(event).x);
    });
    bind("press_filmstrip", [this](Rml::Event & event, const Arguments &) {
        if (event.GetParameter("button", 0) == 0)
            m_events.pressFilmstrip(mouseOf(event).x);
    });
    bind("wheel_filmstrip", [this](Rml::Event & event, const Arguments &) {
        m_events.turnWheelOnFilmstrip(event.GetParameter("wheel_delta_y", 0.0f) + event.GetParameter("wheel_delta_x", 0.0f));
        event.StopPropagation();
    });
    bind("press_large", [this](Rml::Event & event, const Arguments &) {
        if (event.GetParameter("button", 0) == 0)
            m_events.pressLarge({mouseOf(event).x, mouseOf(event).y});
    });
    bind("wheel_large", [this](Rml::Event & event, const Arguments &) {
        if (event.GetParameter("wheel_delta_y", 0.0f) == 0.0f)
            return;
        m_events.turnWheelOnLarge(-event.GetParameter("wheel_delta_y", 0.0f), {mouseOf(event).x, mouseOf(event).y});
        event.StopPropagation();
    });
    bind("click_filter_star", [this](Rml::Event & event, const Arguments &) {
        if (auto * stars = rmlui_dynamic_cast<StarsElement *>(event.GetCurrentElement()); stars && !stars->isSecondClick())
            m_events.clickFilterStar(stars->starAt(mouseOf(event).x));
    });
    bind("press_curve", [this](Rml::Event & event, const Arguments &) {
        if (event.GetParameter("button", 0) == 0)
            m_events.pressCurve(pointerOnCurve(mouseOf(event).x, mouseOf(event).y));
    });
    bind("double_click_curve", [this](Rml::Event &, const Arguments &) { m_events.doubleClickCurve(); });
    bind("curve_key", [this](Rml::Event & event, const Arguments &) { pressCurveKey(event); });
    bind("press_photo", [this](Rml::Event & event, const Arguments &) {
        if (event.GetParameter("button", 0) == 0)
            m_events.pressPhoto(canvasPoint(mouseOf(event).x, mouseOf(event).y));
    });
    bind("press_compare_line", [this](Rml::Event & event, const Arguments &) {
        if (event.GetParameter("button", 0) == 0)
            m_events.pressCompareLine(canvasPoint(mouseOf(event).x, mouseOf(event).y));
    });
    bind("centre_compare_line", [this](Rml::Event &, const Arguments &) { m_events.centreCompareLine(); });
    bind("choose_crop_ratio", [this](Rml::Event &, const Arguments & arguments) {
        m_events.chooseCropRatio(firstText(arguments));
    });
    bind("double_click_photo", [this](Rml::Event & event, const Arguments &) {
        m_events.doubleClickPhoto(canvasPoint(mouseOf(event).x, mouseOf(event).y));
    });
    bind("wheel_photo", [this](Rml::Event & event, const Arguments &) {
        if (event.GetParameter("wheel_delta_y", 0.0f) == 0.0f)
            return;
        m_events.turnWheel(-event.GetParameter("wheel_delta_y", 0.0f),
            canvasPoint(mouseOf(event).x, mouseOf(event).y));
        event.StopPropagation();
    });
}

bool Ui::findElements(Rml::ElementDocument & document)
{
    bool is_complete = true;
    for (const char * selector : ELEMENTS)
        if (!document.QuerySelector(selector))
        {
            logging::error("The layout {} has no {}", m_layout->name, selector);
            is_complete = false;
        }
    if (!is_complete)
        return false;
    Rml::Element * gallery = document.GetElementById("gallery");
    if (m_gallery)
        m_gallery->moveTo(*gallery);
    else
        m_gallery = std::make_unique<GalleryView>(*gallery, m_thumbnails, m_texts, GalleryView::Callbacks{
            .on_click = [this](int index, PhotoClick click) { m_events.clickPhoto(index, click); },
            .on_star = [this](int index, int star) { m_events.clickStar(index, star); },
            .on_tile = [this](int tile, PhotoClick click) { m_events.clickTile(tile, click); },
            .on_day = [this](const PhotoDay & day, bool adds) { m_events.clickDay(day, adds); },
            .on_group = [this](int photo, GroupClick click) { m_events.clickGroup(photo, click); }});
    m_model.DirtyVariable("cell_size");
    m_model.DirtyVariable("picture_size");
    m_photo = rmlui_dynamic_cast<PhotoElement *>(document.GetElementById("photo"));
    m_photo->attach(m_picture, m_picture_before);
    m_behind = rmlui_dynamic_cast<PhotoElement *>(document.GetElementById("behind"));
    m_behind->attach(m_picture_map, m_picture_map);
    m_map = std::make_unique<MapView>(*document.GetElementById("map"));
    m_canvas = m_photo->Closest(".canvas");
    m_split.reset();
    m_histogram = rmlui_dynamic_cast<HistogramElement *>(document.GetElementById("histogram"));
    m_curve = rmlui_dynamic_cast<CurveElement *>(document.GetElementById("curve"));
    m_crop = rmlui_dynamic_cast<CropElement *>(document.GetElementById("crop"));
    m_spots = rmlui_dynamic_cast<SpotElement *>(document.GetElementById("spots"));
    m_gradients = rmlui_dynamic_cast<GradientElement *>(document.GetElementById("gradients"));
    m_label = document.GetElementById("label");
    return true;
}

void Ui::pressCurveKey(Rml::Event & event)
{
    const int key = event.GetParameter("key_identifier", 0);
    const bool control = event.GetParameter("ctrl_key", 0) != 0;
    switch (key)
    {
    case Rml::Input::KI_LEFT: control ? m_events.selectCurvePoint(-1) : m_events.stepCurveByKey(-1, 0); break;
    case Rml::Input::KI_RIGHT: control ? m_events.selectCurvePoint(1) : m_events.stepCurveByKey(1, 0); break;
    case Rml::Input::KI_UP: m_events.stepCurveByKey(0, 1); break;
    case Rml::Input::KI_DOWN: m_events.stepCurveByKey(0, -1); break;
    case Rml::Input::KI_DELETE:
    case Rml::Input::KI_BACK: m_events.removeCurvePoint(); break;
    default: return;
    }
    event.StopPropagation();
}

void Ui::press(Rml::Event & event, const std::string & param)
{
    Rml::Element * rail = event.GetCurrentElement()->QuerySelector(".rail");
    Rml::Element * thumb = event.GetCurrentElement()->QuerySelector(".thumb");
    if (!rail || !thumb || event.GetParameter("button", 0) != 0)
        return;
    m_rail_start = rail->GetAbsoluteOffset(Rml::BoxArea::Content).x;
    m_rail_width = std::max(1.0f, rail->GetBox().GetSize().x);
    m_rail_top = rail->GetAbsoluteOffset(Rml::BoxArea::Content).y;
    const bool grabs_anywhere = event.GetCurrentElement()->HasAttribute(GRABS_ANYWHERE);
    m_events.pressSlider(param, pointerOnSlider({mouseOf(event).x, mouseOf(event).y}),
        grabs_anywhere ? std::numeric_limits<float>::max() : thumb->GetBox().GetSize().x * 0.5f / m_rail_width);
}

Rml::Context & Ui::context()
{
    return *m_context;
}

void Ui::setSize(model::Size size, float scale)
{
    m_context->SetDimensions({size.width, size.height});
    m_context->SetDensityIndependentPixelRatio(scale);
}

void Ui::show(const WindowContent & content)
{
    m_curve->showPoints(content.curve_handles);
    const auto take = [this](const auto & name, auto & old, const auto & now) {
        if (old == now)
            return;
        old = now;
        m_model.DirtyVariable(name);
    };
    forEachField([&](const char * name, auto member) { take(name, m_content.*member, content.*member); });
    take("search_text", m_content.search_text, content.search_text);
    take("film_height", m_content.film_height, content.film_height);
    for (size_t i = 0; i < content.actions.size(); ++i)
    {
        if (m_content.actions[i] == content.actions[i])
            continue;
        take(ON + std::string(ACTIONS[i].name), m_content.actions[i].is_on, content.actions[i].is_on);
        take(ENABLED + std::string(ACTIONS[i].name), m_content.actions[i].is_enabled, content.actions[i].is_enabled);
    }
}

void Ui::update()
{
    m_context->Update();
    if (!m_content.in_gallery)
        refreshTextFields();
    m_context->Update();
    if (m_content.help.empty() && !m_labelled && m_content.slider.name.empty())
        return;
    placeHelp();
    placeLabel();
    placeSliderValue();
    m_context->Update();
}

void Ui::placeHelp()
{
    if (m_content.help.empty())
        return;
    if (Rml::Element * button = m_document->QuerySelector("[topic=\"" + m_content.help + "\"]"))
        place(m_document->GetElementById("help"), button, button->IsClassSet("help-button") ? PopupSide::Left : PopupSide::Below,
            HELP_GAP);
}

void Ui::placeLabel()
{
    if (m_labelled)
        place(m_label, m_labelled.get(), PopupSide::Below, LABEL_GAP);
}

void Ui::placeSliderValue()
{
    Rml::Element * value = m_content.slider.name.empty() ? nullptr : m_document->QuerySelector(".slider-value");
    if (!value)
        return;
    const Rml::Vector2f size = value->GetBox().GetSize(Rml::BoxArea::Border);
    const Rml::Vector2i window = m_context->GetDimensions();
    move(value, placeAboveFinger(m_on_slider, m_rail_top, {size.x, size.y}, {window.x, window.y},
        m_context->GetDensityIndependentPixelRatio()));
}

void Ui::place(Rml::Element * popup, Rml::Element * control, PopupSide side, float gap)
{
    const Rml::Vector2f offset = control->GetAbsoluteOffset(Rml::BoxArea::Border);
    const Rml::Vector2f size = control->GetBox().GetSize(Rml::BoxArea::Border);
    const Rml::Vector2f popup_size = popup->GetBox().GetSize(Rml::BoxArea::Border);
    const Rml::Vector2i window = m_context->GetDimensions();
    const model::Point point = placePopup({offset.x, offset.y, size.x, size.y}, {popup_size.x, popup_size.y},
        {window.x, window.y}, side, gap * m_context->GetDensityIndependentPixelRatio());
    move(popup, point);
}

Rml::Element * Ui::findLabelled() const
{
    for (Rml::Element * element = m_context->GetHoverElement(); element; element = element->GetParentNode())
        for (int i = 0; i < element->GetNumChildren(); ++i)
            if (element->GetChild(i)->IsClassSet(TIP))
                return element;
    return nullptr;
}

const void * Ui::labelledControl() const
{
    return findLabelled();
}

void Ui::showLabel()
{
    Rml::Element * control = findLabelled();
    if (!control)
        return hideLabel();
    m_labelled = ElementPointer(*control);
    m_label->SetInnerRML(control->QuerySelector(std::string(".") + TIP)->GetInnerRML());
    m_label->SetClass("shown", true);
}

void Ui::hideLabel()
{
    m_labelled.reset();
    m_label->SetClass("shown", false);
}

void Ui::refreshTextFields()
{
    Rml::ElementList fields;
    m_document->QuerySelectorAll(fields, "input.value");
    for (Rml::Element * field : fields)
    {
        const std::string param = field->GetAttribute<Rml::String>(PARAM, "");
        const auto refresh = [&](const Control & control) {
            if (control.name == param && field->GetAttribute<Rml::String>(SHOWN, "") != control.text &&
                (field != textField() || !isChanged(field)))
                setText(field, control.text);
        };
        refresh(m_content.angle);
        refresh(m_content.fine);
        std::ranges::for_each(m_content.gradient.controls, refresh);
        for (const auto * sections : {&m_content.sections, &m_content.sections_below})
            for (const ControlSection & section : *sections)
                std::ranges::for_each(section.controls, refresh);
    }
}

MapView & Ui::map()
{
    return *m_map;
}

GalleryView & Ui::gallery()
{
    return *m_gallery;
}

Rml::ElementDocument & Ui::document()
{
    return *m_document;
}

const Texts & Ui::texts() const
{
    return m_texts;
}

void Ui::focusSearch()
{
    m_document->GetElementById("search")->Focus();
}

float Ui::length(const char * name, float usual) const
{
    return m_document->GetAttribute<float>(name, usual) * m_context->GetDensityIndependentPixelRatio();
}

model::Size Ui::canvasSize() const
{
    const Rml::Vector2f size = m_photo->GetBox().GetSize().Round();
    return {int32_t(size.x), int32_t(size.y)};
}

model::Point Ui::canvasPoint(float x, float y) const
{
    const Rml::Vector2f point = Rml::Vector2f(x, y) - m_photo->position();
    return {point.x, point.y};
}

void Ui::showHistogram(const std::optional<HistogramShape> & shape)
{
    m_histogram->show(shape);
}

void Ui::showCurve(std::vector<float> line)
{
    m_curve->show(std::move(line));
}

void Ui::showTones(const std::optional<HistogramLine> & before, const std::optional<HistogramLine> & after)
{
    m_curve->showTones(before, after);
}

bool Ui::isCurveVisible() const
{
    if (!m_curve->IsVisible(true))
        return false;
    Rml::Element * settings = m_curve->Closest(".settings");
    const float top = settings->GetAbsoluteOffset(Rml::BoxArea::Border).y;
    const float curve_top = m_curve->GetAbsoluteOffset(Rml::BoxArea::Border).y;
    return curve_top < top + settings->GetBox().GetSize().y && curve_top + m_curve->GetBox().GetSize().y > top;
}

std::string Ui::sectionOfTitle(Rml::Element * element) const
{
    for (; element; element = element->GetParentNode())
        if (element->Matches(".settings .heading"))
            return element->GetParentNode()->GetAttribute<Rml::String>(SECTION, "");
    return {};
}

CurvePointer Ui::pointerOnCurve(float x, float y) const
{
    const Rml::Vector2f size = m_curve->GetBox().GetSize();
    const Rml::Vector2f place = (Rml::Vector2f(x, y) - m_curve->GetAbsoluteOffset(Rml::BoxArea::Content)) / size;
    const float dp = m_context->GetDensityIndependentPixelRatio();
    CurvePointer pointer{{place.x, 1.0f - place.y}, {size.x / dp, size.y / dp}};
    pointer.reach = m_document->GetAttribute<float>("curve_reach", pointer.reach);
    pointer.line_reach = m_document->GetAttribute<float>("curve_line_reach", pointer.line_reach);
    return pointer;
}

void Ui::placePicture(PictureOutline outline)
{
    m_photo->SetClass("ready", !outline.empty());
    m_photo->place(std::move(outline));
}

void Ui::placeBehind(PictureOutline outline)
{
    m_behind->place(std::move(outline));
}

void Ui::splitPicture(const std::optional<Split> & split)
{
    if (split == m_split)
        return;
    const bool is_new = split && !m_split;
    m_split = split;
    m_photo->split(split.transform([](const Split & now) { return int(now.line); }));
    m_canvas->SetClass("comparing", split.has_value());
    m_canvas->SetClass("splitting", split && split->is_dragged);
    if (!split)
        return;
    if (is_new) // the labels get their size
        m_context->Update();
    const auto width = [](Rml::Element * element) { return element->GetBox().GetSize(Rml::BoxArea::Border).x; };
    const PixelRect & photo = split->photo;
    Rml::Element * line = m_document->GetElementById("compare-line");
    move(line, {split->line - width(line) * 0.5f, photo.y});
    line->SetProperty(Rml::PropertyId::Height, Rml::Property(photo.height, Rml::Unit::PX));

    const float gap = SIDE_GAP * m_context->GetDensityIndependentPixelRatio();
    Rml::Element * before = m_document->GetElementById("side-before"), * after = m_document->GetElementById("side-after");
    const float before_left = photo.x + gap, after_left = photo.x + photo.width - gap - width(after);
    move(before, {before_left, photo.y + gap});
    move(after, {after_left, photo.y + gap});
    before->SetClass("hidden", before_left + width(before) + gap > split->line);
    after->SetClass("hidden", after_left - gap < split->line);
}

void Ui::showCrop(const PixelRect & frame, bool with_grid)
{
    m_crop->show(frame, with_grid);
}

void Ui::showToolCursor(const char * cursor)
{
    if (const Rml::Element * hovered = m_context->GetHoverElement(); cursor && (hovered == m_crop || hovered == m_photo))
        m_system.SetMouseCursor(cursor);
}

void Ui::showSpots(std::vector<SpotMark> marks)
{
    m_spots->show(std::move(marks));
}

void Ui::showGradients(std::vector<GradientMark> marks)
{
    m_gradients->show(std::move(marks));
}

void Ui::showZoomFrame(const std::optional<PixelRect> & frame)
{
    Rml::Element * element = m_document->GetElementById("zoom-frame");
    element->SetClass("shown", frame.has_value());
    if (!frame)
        return;
    move(element, {frame->x, frame->y});
    element->SetProperty(Rml::PropertyId::Width, Rml::Property(frame->width, Rml::Unit::PX));
    element->SetProperty(Rml::PropertyId::Height, Rml::Property(frame->height, Rml::Unit::PX));
}

float Ui::pointerOnSlider(model::Point point)
{
    m_on_slider = point;
    return (point.x - m_rail_start) / m_rail_width;
}

system::TitleBar::Area Ui::titleBarArea(int x, int y) const
{
    using Area = system::TitleBar::Area;
    const Rml::Vector2f point(static_cast<float>(x), static_cast<float>(y));
    if (isWithin(m_context->GetElementAtPoint(point), "#dialog, #menu"))
        return Area::Content;
    for (const Rml::Element * element = m_context->GetElementAtPoint(point, nullptr, m_document); element;
         element = element->GetParentNode())
    {
        if (element->IsClassSet("maximise"))
            return Area::Maximise;
        if (element->GetTagName() == "button" || element->GetTagName() == "input")
            return Area::Content;
        if (element->GetId() == "topbar" || element->GetId() == "large-top" || element->GetId() == "beside-top")
            return Area::Drag;
    }
    return Area::Content;
}

Rml::Element * Ui::textField() const
{
    Rml::Element * focus = m_context->GetFocusElement();
    return focus && focus->GetTagName() == "input" && focus->GetAttribute<Rml::String>("type", "") == "text" ? focus : nullptr;
}

bool Ui::isTyping() const
{
    return textField();
}

bool Ui::isOnCurve() const
{
    return m_context->GetFocusElement() == m_curve;
}

bool Ui::isInHelp() const
{
    return isWithin(m_context->GetHoverElement(), "#help, [topic]");
}

bool Ui::isOnButton() const
{
    const Rml::Element * focus = m_context->GetFocusElement();
    return focus && focus->GetTagName() == "button" && focus->IsPseudoClassSet("focus-visible");
}

bool Ui::dropTypedText()
{
    Rml::Element * field = textField();
    if (!field || !isChanged(field))
        return false;
    setText(field, field->GetAttribute<Rml::String>(SHOWN, ""));
    return true;
}

void Ui::leaveTextField()
{
    if (Rml::Element * field = textField())
        field->Blur();
}

void Ui::leavePanel()
{
    leaveTextField();
    if (Rml::Element * focus = m_context->GetFocusElement(); isWithin(focus, ".settings, .crop-panel, .gradient-settings"))
        focus->Blur();
}

void Ui::editText(const SDL_TextEditingEvent & event)
{
    m_text_input.HandleEdit(event);
}

int Ui::warnings() const
{
    return m_system.warnings;
}
}
