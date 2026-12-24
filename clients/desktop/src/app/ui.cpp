#include "app/ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <RmlUi/Core.h>
#include <RmlUi/Core/ElementInstancer.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include "app/icon_element.h"
#include "app/stars_element.h"
#include "system/system.h"

namespace desktop
{
namespace
{
constexpr const char * MAIN_FILE = "ui/main.rml";
constexpr const char * SHOWN = "shown"; /// the text a field got from us
constexpr const char * PARAM = "param";
constexpr const char * TOPIC = "topic"; /// of a help button and of its text
constexpr const char * TIP = "tip"; /// the class of the hidden text for the label of a control

constexpr float HELP_GAP = 10.0f; /// dp
constexpr float LABEL_GAP = 6.0f;
constexpr float SIDE_GAP = 12.0f; /// between the names of the sides, the photo and the line

std::string firstText(const Rml::VariantList & arguments, size_t index = 0)
{
    return index < arguments.size() ? arguments[index].Get<Rml::String>() : std::string();
}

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
    }
    return "none";
}
}

bool Ui::SystemInterface::LogMessage(Rml::Log::Type type, const Rml::String & message)
{
    if (type <= Rml::Log::LT_WARNING)
    {
        ++warnings;
        std::fprintf(stderr, "RmlUi: %s\n", message.c_str());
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
    const gpu::UiTexture & picture, const gpu::UiTexture & picture_before, gpu::ThumbnailAtlas & thumbnails,
    const Texts & texts, UiEvents & events)
{
    std::unique_ptr<Ui> ui(new Ui(window, picture, picture_before, thumbnails, texts, events));
    if (const auto started = ui->start(renderer); !started)
        return std::unexpected(started.error());
    return ui;
}

Ui::Ui(SDL_Window * window, const gpu::UiTexture & picture, const gpu::UiTexture & picture_before,
    gpu::ThumbnailAtlas & thumbnails, const Texts & texts, UiEvents & events) :
    m_window(window), m_picture(picture), m_picture_before(picture_before), m_thumbnails(thumbnails), m_texts(texts), m_events(events), m_system(window)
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
    const std::optional<std::string> rml = readFile(programFolder() / MAIN_FILE);
    Rml::ElementDocument * document = rml ?
        m_context->LoadDocumentFromMemory(m_texts.translateRml(*rml), MAIN_FILE) : nullptr;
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

bool Ui::reload()
{
    leaveTextField();
    hideLabel();
    Rml::ElementDocument * old = m_document;
    if (!loadDocument())
        return false;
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

    constructor.Bind("has_photo", &m_content.has_photo);
    constructor.Bind("photo_name", &m_content.photo_name);
    constructor.Bind("photo_details", &m_content.photo_details);
    constructor.Bind("opening", &m_content.opening);
    constructor.Bind("not_found", &m_content.not_found);
    constructor.Bind("save_text", &m_content.save_text);
    constructor.Bind("save_problem", &m_content.save_problem);
    constructor.Bind("undo_label", &m_content.undo_label);
    constructor.Bind("redo_label", &m_content.redo_label);
    constructor.Bind("undo_hint", &m_content.undo_hint);
    constructor.Bind("redo_hint", &m_content.redo_hint);
    constructor.Bind("can_change", &m_content.can_change);
    constructor.Bind("sections", &m_content.sections);
    constructor.Bind("curve", &m_content.curve);
    constructor.Bind("curve_section", &m_content.curve_section);
    constructor.Bind("curve_input", &m_content.curve_input);
    constructor.Bind("curve_output", &m_content.curve_output);
    constructor.Bind("curve_background", &m_content.curve_background);
    constructor.Bind("curve_shows_after", &m_content.curve_shows_after);
    constructor.Bind("help", &m_content.help);
    constructor.Bind("shadows_text", &m_content.shadows_text);
    constructor.Bind("highlights_text", &m_content.highlights_text);
    constructor.Bind("clips_shadows", &m_content.clips_shadows);
    constructor.Bind("clips_highlights", &m_content.clips_highlights);
    constructor.Bind("marks_clipping", &m_content.marks_clipping);
    constructor.Bind("shows_before", &m_content.shows_before);
    constructor.Bind("compares", &m_content.compares);
    constructor.Bind("can_show_before", &m_content.can_show_before);
    constructor.Bind("tool", &m_content.tool);
    constructor.Bind("crop_ratios", &m_content.crop_ratios);
    constructor.Bind("can_swap_crop", &m_content.can_swap_crop);
    constructor.Bind("can_reset_crop", &m_content.can_reset_crop);
    constructor.Bind("spot_count", &m_content.spot_count);
    constructor.Bind("shows_circles", &m_content.shows_circles);
    constructor.Bind("can_remove_spot", &m_content.can_remove_spot);
    constructor.Bind("angle", &m_content.angle);
    constructor.Bind("measuring", &m_content.measuring);
    constructor.Bind("notice", &m_content.notice);
    constructor.Bind("zoom_text", &m_content.zoom_text);
    constructor.Bind("zoom_fit", &m_content.zoom_fit);
    constructor.Bind("zoom_full", &m_content.zoom_full);
    constructor.Bind("badge", &m_content.badge);
    constructor.Bind("in_gallery", &m_content.in_gallery);
    constructor.Bind("folder_name", &m_content.folder_name);
    constructor.Bind("photo_count", &m_content.photo_count);
    constructor.Bind("empty_gallery", &m_content.empty_gallery);
    constructor.Bind("sort_name", &m_content.sort_name);
    constructor.Bind("descending", &m_content.descending);
    constructor.Bind("sorts_by_sharpness", &m_content.sorts_by_sharpness);
    constructor.Bind("sharpness_text", &m_content.sharpness_text);
    constructor.Bind("is_measuring_sharpness", &m_content.is_measuring_sharpness);
    constructor.Bind("shows_all", &m_content.shows_all);
    constructor.Bind("filter_rating", &m_content.filter_rating);
    constructor.Bind("filter_picked", &m_content.filter_picked);
    constructor.Bind("filter_unflagged", &m_content.filter_unflagged);
    constructor.Bind("filter_rejected", &m_content.filter_rejected);
    constructor.Bind("filter_edited", &m_content.filter_edited);
    constructor.Bind("has_edited_filter", &m_content.has_edited_filter);
    constructor.Bind("filter_more", &m_content.filter_more);
    constructor.Bind("has_more_filter", &m_content.has_more_filter);
    constructor.Bind("is_filtered", &m_content.is_filtered);
    constructor.Bind("folders_shown", &m_content.folders_shown);
    constructor.Bind("with_subfolders", &m_content.with_subfolders);
    constructor.Bind("position", &m_content.position);
    constructor.Bind("rating", &m_content.rating);
    constructor.Bind("is_picked", &m_content.is_picked);
    constructor.Bind("is_rejected", &m_content.is_rejected);
    constructor.Bind("has_previous", &m_content.has_previous);
    constructor.Bind("has_next", &m_content.has_next);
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
    constructor.Bind("selection", &m_content.selection);
    constructor.Bind("can_paste", &m_content.can_paste);
    constructor.Bind("info_shown", &m_content.info_shown);
    constructor.Bind("info_name", &m_content.info_name);
    constructor.Bind("info_edited", &m_content.info_edited);
    constructor.Bind("info_raw_jpeg", &m_content.info_raw_jpeg);
    constructor.Bind("info_jpeg", &m_content.info_jpeg);
    constructor.Bind("is_jpeg", &m_content.is_jpeg);
    constructor.Bind("can_mark", &m_content.can_mark);
    constructor.Bind("info_rows", &m_content.info_rows);
    constructor.Bind("hidden_jpegs", &m_content.hidden_jpegs);
    constructor.Bind("import_place", &m_content.import_place);
    constructor.Bind("import_tip", &m_content.import_tip);
    constructor.Bind("can_tidy", &m_content.can_tidy);
    constructor.Bind("can_make_folder", &m_content.can_make_folder);
    constructor.Bind("own_title_bar", &m_content.own_title_bar);
    constructor.Bind("maximised", &m_content.maximised);
    constructor.Bind("active", &m_content.active);
    constructor.Bind("maximise_hovered", &m_content.maximise_hovered);
    constructor.Bind("maximise_pressed", &m_content.maximise_pressed);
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
        if (const auto action = findAction(firstText(arguments)))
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
    bind("files", [this](Rml::Event &, const Arguments & arguments) { m_events.runFileAction(firstText(arguments)); });
    bind("click_star", [this](Rml::Event & event, const Arguments &) {
        if (auto * stars = rmlui_dynamic_cast<StarsElement *>(event.GetCurrentElement()); stars && !stars->isSecondClick())
            m_events.clickStar(stars->starAt(mouseOf(event).x));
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
    bind("press_crop", [this](Rml::Event & event, const Arguments &) {
        if (event.GetParameter("button", 0) == 0)
            m_events.pressCrop(canvasPoint(mouseOf(event).x, mouseOf(event).y));
    });
    bind("choose_crop_ratio", [this](Rml::Event &, const Arguments & arguments) {
        m_events.chooseCropRatio(firstText(arguments));
    });
    bind("double_click_photo", [this](Rml::Event & event, const Arguments &) {
        m_events.doubleClickPhoto(canvasPoint(mouseOf(event).x, mouseOf(event).y));
    });
    bind("wheel_photo", [this](Rml::Event & event, const Arguments &) {
        m_events.turnWheel(-event.GetParameter("wheel_delta_y", 0.0f),
            canvasPoint(mouseOf(event).x, mouseOf(event).y));
        event.StopPropagation();
    });
}

bool Ui::findElements(Rml::ElementDocument & document)
{
    Rml::Element * gallery = document.GetElementById("gallery");
    auto * photo = rmlui_dynamic_cast<PhotoElement *>(document.GetElementById("photo"));
    auto * histogram = rmlui_dynamic_cast<HistogramElement *>(document.GetElementById("histogram"));
    auto * curve = rmlui_dynamic_cast<CurveElement *>(document.GetElementById("curve"));
    auto * crop = rmlui_dynamic_cast<CropElement *>(document.GetElementById("crop"));
    auto * spots = rmlui_dynamic_cast<SpotElement *>(document.GetElementById("spots"));
    Rml::Element * label = document.GetElementById("label");
    Rml::Element * canvas = photo ? photo->Closest(".canvas") : nullptr;
    if (!gallery || !gallery->QuerySelector(".cells") || !document.GetElementById("tree") || !photo || !histogram ||
        !curve || !crop || !spots || !label || !canvas || !document.GetElementById("compare-line") ||
        !document.GetElementById("side-before") || !document.GetElementById("side-after"))
        return false;
    if (m_gallery)
        m_gallery->moveTo(*gallery);
    else
        m_gallery = std::make_unique<GalleryView>(*gallery, m_thumbnails, m_texts, GalleryView::Callbacks{
            .on_click = [this](int index, PhotoClick click) { m_events.clickPhoto(index, click); },
            .on_star = [this](int index, int star) { m_events.clickStar(index, star); }});
    m_model.DirtyVariable("cell_size");
    m_photo = photo;
    m_photo->attach(m_picture, m_picture_before);
    m_canvas = canvas;
    m_split.reset();
    m_histogram = histogram;
    m_curve = curve;
    m_crop = crop;
    m_spots = spots;
    m_label = label;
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
    m_events.pressSlider(param, pointerOnSlider(mouseOf(event).x), thumb->GetBox().GetSize().x * 0.5f / m_rail_width);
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
    const auto take = [&](const char * name, auto member) {
        if (m_content.*member == content.*member)
            return;
        m_content.*member = content.*member;
        m_model.DirtyVariable(name);
    };
    take("has_photo", &WindowContent::has_photo);
    take("photo_name", &WindowContent::photo_name);
    take("photo_details", &WindowContent::photo_details);
    take("opening", &WindowContent::opening);
    take("not_found", &WindowContent::not_found);
    take("save_text", &WindowContent::save_text);
    take("save_problem", &WindowContent::save_problem);
    take("undo_label", &WindowContent::undo_label);
    take("redo_label", &WindowContent::redo_label);
    take("undo_hint", &WindowContent::undo_hint);
    take("redo_hint", &WindowContent::redo_hint);
    take("can_change", &WindowContent::can_change);
    take("sections", &WindowContent::sections);
    take("curve", &WindowContent::curve);
    take("curve_section", &WindowContent::curve_section);
    take("curve_input", &WindowContent::curve_input);
    take("curve_output", &WindowContent::curve_output);
    take("curve_background", &WindowContent::curve_background);
    take("curve_shows_after", &WindowContent::curve_shows_after);
    take("help", &WindowContent::help);
    take("shadows_text", &WindowContent::shadows_text);
    take("highlights_text", &WindowContent::highlights_text);
    take("clips_shadows", &WindowContent::clips_shadows);
    take("clips_highlights", &WindowContent::clips_highlights);
    take("marks_clipping", &WindowContent::marks_clipping);
    take("shows_before", &WindowContent::shows_before);
    take("compares", &WindowContent::compares);
    take("can_show_before", &WindowContent::can_show_before);
    take("tool", &WindowContent::tool);
    take("crop_ratios", &WindowContent::crop_ratios);
    take("can_swap_crop", &WindowContent::can_swap_crop);
    take("can_reset_crop", &WindowContent::can_reset_crop);
    take("spot_count", &WindowContent::spot_count);
    take("shows_circles", &WindowContent::shows_circles);
    take("can_remove_spot", &WindowContent::can_remove_spot);
    take("angle", &WindowContent::angle);
    take("measuring", &WindowContent::measuring);
    take("notice", &WindowContent::notice);
    take("zoom_text", &WindowContent::zoom_text);
    take("zoom_fit", &WindowContent::zoom_fit);
    take("zoom_full", &WindowContent::zoom_full);
    take("badge", &WindowContent::badge);
    take("in_gallery", &WindowContent::in_gallery);
    take("folder_name", &WindowContent::folder_name);
    take("photo_count", &WindowContent::photo_count);
    take("empty_gallery", &WindowContent::empty_gallery);
    take("sort_name", &WindowContent::sort_name);
    take("descending", &WindowContent::descending);
    take("sorts_by_sharpness", &WindowContent::sorts_by_sharpness);
    take("sharpness_text", &WindowContent::sharpness_text);
    take("is_measuring_sharpness", &WindowContent::is_measuring_sharpness);
    take("shows_all", &WindowContent::shows_all);
    take("filter_rating", &WindowContent::filter_rating);
    take("filter_picked", &WindowContent::filter_picked);
    take("filter_unflagged", &WindowContent::filter_unflagged);
    take("filter_rejected", &WindowContent::filter_rejected);
    take("filter_edited", &WindowContent::filter_edited);
    take("has_edited_filter", &WindowContent::has_edited_filter);
    take("filter_more", &WindowContent::filter_more);
    take("has_more_filter", &WindowContent::has_more_filter);
    take("is_filtered", &WindowContent::is_filtered);
    take("folders_shown", &WindowContent::folders_shown);
    take("with_subfolders", &WindowContent::with_subfolders);
    take("position", &WindowContent::position);
    take("rating", &WindowContent::rating);
    take("is_picked", &WindowContent::is_picked);
    take("is_rejected", &WindowContent::is_rejected);
    take("has_previous", &WindowContent::has_previous);
    take("has_next", &WindowContent::has_next);
    take("search_text", &WindowContent::search_text);
    take("selection", &WindowContent::selection);
    take("can_paste", &WindowContent::can_paste);
    take("info_shown", &WindowContent::info_shown);
    take("info_name", &WindowContent::info_name);
    take("info_edited", &WindowContent::info_edited);
    take("info_raw_jpeg", &WindowContent::info_raw_jpeg);
    take("info_jpeg", &WindowContent::info_jpeg);
    take("is_jpeg", &WindowContent::is_jpeg);
    take("can_mark", &WindowContent::can_mark);
    take("info_rows", &WindowContent::info_rows);
    take("hidden_jpegs", &WindowContent::hidden_jpegs);
    take("import_place", &WindowContent::import_place);
    take("import_tip", &WindowContent::import_tip);
    take("can_tidy", &WindowContent::can_tidy);
    take("can_make_folder", &WindowContent::can_make_folder);
    take("own_title_bar", &WindowContent::own_title_bar);
    take("maximised", &WindowContent::maximised);
    take("active", &WindowContent::active);
    take("maximise_hovered", &WindowContent::maximise_hovered);
    take("maximise_pressed", &WindowContent::maximise_pressed);
}

void Ui::update()
{
    m_context->Update();
    if (!m_content.in_gallery)
        refreshTextFields();
    m_context->Update();
    if (m_content.help.empty() && !m_labelled)
        return;
    placeHelp();
    placeLabel();
    m_context->Update();
}

void Ui::placeHelp()
{
    if (m_content.help.empty())
        return;
    if (Rml::Element * button = m_document->QuerySelector(".help-button[topic=\"" + m_content.help + "\"]"))
        place(m_document->GetElementById("help"), button, PopupSide::Left, HELP_GAP);
}

void Ui::placeLabel()
{
    if (m_labelled)
        place(m_label, m_labelled.get(), PopupSide::Below, LABEL_GAP);
}

void Ui::place(Rml::Element * popup, Rml::Element * control, PopupSide side, float gap)
{
    const Rml::Vector2f offset = control->GetAbsoluteOffset(Rml::BoxArea::Border);
    const Rml::Vector2f size = control->GetBox().GetSize(Rml::BoxArea::Border);
    const Rml::Vector2f popup_size = popup->GetBox().GetSize(Rml::BoxArea::Border);
    const Rml::Vector2i window = m_context->GetDimensions();
    const model::Point point = placePopup({offset.x, offset.y, size.x, size.y}, {popup_size.x, popup_size.y},
        {window.x, window.y}, side, gap * m_context->GetDensityIndependentPixelRatio());
    popup->SetProperty(Rml::PropertyId::Left, Rml::Property(std::round(point.x), Rml::Unit::PX));
    popup->SetProperty(Rml::PropertyId::Top, Rml::Property(std::round(point.y), Rml::Unit::PX));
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
    m_labelled = control->GetObserverPtr();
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
        for (const ControlSection & section : m_content.sections)
            std::ranges::for_each(section.controls, refresh);
    }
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

CurvePointer Ui::pointerOnCurve(float x, float y) const
{
    const Rml::Vector2f size = m_curve->GetBox().GetSize();
    const Rml::Vector2f place = (Rml::Vector2f(x, y) - m_curve->GetAbsoluteOffset(Rml::BoxArea::Content)) / size;
    const float dp = m_context->GetDensityIndependentPixelRatio();
    return {{place.x, 1.0f - place.y}, {size.x / dp, size.y / dp}};
}

void Ui::placePicture(PictureOutline outline)
{
    m_photo->SetClass("ready", !outline.empty());
    m_photo->place(std::move(outline));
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
    const auto move = [](Rml::Element * element, float left, float top) {
        element->SetProperty(Rml::PropertyId::Left, Rml::Property(std::round(left), Rml::Unit::PX));
        element->SetProperty(Rml::PropertyId::Top, Rml::Property(std::round(top), Rml::Unit::PX));
    };
    const auto width = [](Rml::Element * element) { return element->GetBox().GetSize(Rml::BoxArea::Border).x; };
    const PixelRect & photo = split->photo;
    Rml::Element * line = m_document->GetElementById("compare-line");
    move(line, split->line - width(line) * 0.5f, photo.y);
    line->SetProperty(Rml::PropertyId::Height, Rml::Property(photo.height, Rml::Unit::PX));

    const float gap = SIDE_GAP * m_context->GetDensityIndependentPixelRatio();
    Rml::Element * before = m_document->GetElementById("side-before"), * after = m_document->GetElementById("side-after");
    const float before_left = photo.x + gap, after_left = photo.x + photo.width - gap - width(after);
    move(before, before_left, photo.y + gap);
    move(after, after_left, photo.y + gap);
    before->SetClass("hidden", before_left + width(before) + gap > split->line);
    after->SetClass("hidden", after_left - gap < split->line);
}

void Ui::showCrop(const PixelRect & frame, bool with_grid)
{
    m_crop->show(frame, with_grid);
}

void Ui::showCropPointer(std::optional<FramePart> part)
{
    if (m_context->GetHoverElement() != m_crop)
        return;
    m_system.SetMouseCursor(!part ? "arrow" : *part == FramePart() ? "move" : part->y == 0 ? "sideways" :
        part->x == 0 ? "upright" : part->x == part->y ? "falling" : "rising");
}

void Ui::showSpots(std::vector<SpotMark> marks)
{
    m_spots->show(std::move(marks));
}

void Ui::showSpotPointer(std::optional<SpotTool::Part> part)
{
    if (m_context->GetHoverElement() == m_photo)
        m_system.SetMouseCursor(!part ? "cross" : part == SpotTool::Part::Edge ? "sideways" : "move");
}

float Ui::pointerOnSlider(float x) const
{
    return (x - m_rail_start) / m_rail_width;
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
        if (element->GetId() == "maximise")
            return Area::Maximise;
        if (element->GetTagName() == "button" || element->GetTagName() == "input")
            return Area::Content;
        if (element->GetId() == "topbar")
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
    return isWithin(m_context->GetHoverElement(), "#help, .help-button");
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
    if (Rml::Element * focus = m_context->GetFocusElement(); isWithin(focus, ".settings, .crop-panel"))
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
