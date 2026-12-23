#include "app/dialogs.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Event.h>
#include "app/resources.h"
#include "logic/popup.h"

namespace desktop
{
namespace
{
constexpr const char * FILE_NAME = "ui/dialogs.rml";
constexpr const char * MODEL = "dialogs";
constexpr const char * OPEN = "open"; /// the class of the control of a list
constexpr float SMALLEST_LIST = 150.0f; /// dp
constexpr float LONGEST_LIST = 320.0f;
constexpr float LIST_GAP = 5.0f;

Rml::ElementFormControlInput * fieldOf(Rml::ElementDocument & document)
{
    return rmlui_dynamic_cast<Rml::ElementFormControlInput *>(document.GetElementById("answer"));
}
}

std::unique_ptr<Dialogs> Dialogs::create(Rml::Context & context, const Texts & texts)
{
    std::unique_ptr<Dialogs> dialogs(new Dialogs(context, texts));
    return dialogs->start() ? std::move(dialogs) : nullptr;
}

Dialogs::Dialogs(Rml::Context & context, const Texts & texts) :
    m_context(context), m_texts(texts)
{
}

Dialogs::~Dialogs()
{
    if (m_document)
        m_document->Close();
    m_context.RemoveDataModel(MODEL);
}

bool Dialogs::start()
{
    Rml::DataModelConstructor constructor = m_context.CreateDataModel(MODEL);
    if (!constructor)
        return false;
    constructor.RegisterArray<std::vector<std::string>>();
    if (auto row = constructor.RegisterStruct<DialogRow>())
    {
        row.RegisterMember("label", &DialogRow::label);
        row.RegisterMember("value", &DialogRow::value);
        row.RegisterMember("is_strong", &DialogRow::is_strong);
    }
    constructor.RegisterArray<std::vector<DialogRow>>();
    if (auto button = constructor.RegisterStruct<DialogButton>())
    {
        button.RegisterMember("label", &DialogButton::label);
        button.RegisterMember("is_default", &DialogButton::is_default);
        button.RegisterMember("is_enabled", &DialogButton::is_enabled);
    }
    constructor.RegisterArray<std::vector<DialogButton>>();
    if (auto item = constructor.RegisterStruct<MenuItem>())
    {
        item.RegisterMember("label", &MenuItem::label);
        item.RegisterMember("keys", &MenuItem::keys);
        item.RegisterMember("starts_group", &MenuItem::starts_group);
        item.RegisterMember("is_chosen", &MenuItem::is_chosen);
        item.RegisterMember("is_enabled", &MenuItem::is_enabled);
    }
    constructor.RegisterArray<std::vector<MenuItem>>();
    constructor.Bind("title", &m_content.title);
    constructor.Bind("lines", &m_content.lines);
    constructor.Bind("ending", &m_content.ending);
    constructor.Bind("problem", &m_content.problem);
    constructor.Bind("rows", &m_content.rows);
    constructor.Bind("buttons", &m_content.buttons);
    constructor.Bind("has_progress", &m_content.has_progress);
    constructor.Bind("progress", &m_content.progress);
    constructor.Bind("items", &m_items);
    constructor.Bind("is_dialog", &m_is_dialog);
    constructor.Bind("is_menu", &m_is_menu);
    constructor.Bind("is_list", &m_is_list);
    constructor.Bind("has_input", &m_content.has_input);
    const auto bind = [&](const char * name, void (Dialogs::*function)(size_t)) {
        constructor.BindEventCallback(name,
            [this, function](Rml::DataModelHandle, Rml::Event &, const Rml::VariantList & arguments) {
                (this->*function)(size_t(arguments.front().Get<int>()));
            });
    };
    bind("press", &Dialogs::press);
    bind("choose", &Dialogs::choose);
    constructor.BindEventCallback("press_outside", [this](Rml::DataModelHandle, Rml::Event & event, const Rml::VariantList &) {
        if (event.GetTargetElement() == event.GetCurrentElement())
            closeMenu();
    });
    m_model = constructor.GetModelHandle();
    const std::optional<std::string> rml = readFile(programFolder() / FILE_NAME);
    m_document = rml ? m_context.LoadDocumentFromMemory(*rml, FILE_NAME) : nullptr;
    return m_document && fieldOf(*m_document) && m_document->GetElementById("menu");
}

void Dialogs::show(DescribeDialog describe, std::optional<std::string> input)
{
    closeMenu();
    m_describe = std::move(describe);
    m_input = std::move(input);
    m_is_dialog = true;
    m_dialog_is_new = true;
    ++m_number;
}

void Dialogs::openMenu(std::vector<MenuItem> items)
{
    closeMenu();
    m_items = std::move(items);
    m_is_menu = true;
    m_menu_is_new = true;
}

void Dialogs::showMenu(std::vector<MenuItem> items, model::Point place)
{
    openMenu(std::move(items));
    m_is_list = false;
    m_place = place;
}

void Dialogs::showList(Rml::Element & control, std::vector<MenuItem> items)
{
    openMenu(std::move(items));
    m_is_list = true;
    m_control = control.GetObserverPtr();
    control.SetClass(OPEN, true);
}

void Dialogs::closeMenu()
{
    if (!m_is_menu)
        return;
    m_is_menu = false;
    m_menu_is_new = false;
    m_model.DirtyVariable("is_menu");
    if (!m_is_dialog)
        m_document->Hide();
    if (m_control)
    {
        m_control->SetClass(OPEN, false);
        m_control->Focus();
        m_control.reset();
    }
}

void Dialogs::close()
{
    closeMenu();
    if (!m_is_dialog)
        return;
    m_is_dialog = false;
    m_dialog_is_new = false;
    m_describe = nullptr;
    m_cancel = nullptr;
    ++m_number;
    m_document->Hide();
}

bool Dialogs::isOpen() const
{
    return m_is_dialog || m_is_menu;
}

bool Dialogs::isDialog() const
{
    return m_is_dialog;
}

bool Dialogs::isMenu() const
{
    return m_is_menu;
}

uint64_t Dialogs::number() const
{
    return m_number;
}

std::string Dialogs::input() const
{
    return fieldOf(*m_document)->GetValue();
}

Rml::ElementDocument & Dialogs::document()
{
    return *m_document;
}

void Dialogs::pullToFront()
{
    m_document->PullToFront();
}

void Dialogs::press(size_t button)
{
    if (!m_describe || button >= m_content.buttons.size() || !m_content.buttons[button].is_enabled)
        return;
    const std::function<void()> action = m_content.buttons[button].action;
    action();
}

void Dialogs::choose(size_t item)
{
    if (!m_is_menu || item >= m_items.size() || !m_items[item].is_enabled)
        return;
    const std::function<void()> action = m_items[item].action;
    closeMenu();
    action();
}

Rml::ElementList Dialogs::buttons() const
{
    Rml::ElementList elements;
    m_document->QuerySelectorAll(elements, m_is_menu ? "#menu button" : ".dialog-buttons button");
    return elements;
}

void Dialogs::moveInMenu(int step)
{
    Rml::ElementList items = buttons();
    std::erase_if(items, [](Rml::Element * item) { return item->IsClassSet("off"); });
    if (items.empty())
        return;
    const auto current = std::ranges::find(items, m_context.GetFocusElement());
    const int count = int(items.size());
    const int index = current == items.end() ? (step > 0 ? 0 : count - 1) :
        (int(current - items.begin()) + step + count) % count;
    focusItem(*items[size_t(index)]);
}

void Dialogs::focusItem(Rml::Element & item)
{
    item.Focus(true);
    item.ScrollIntoView({Rml::ScrollAlignment::Nearest, Rml::ScrollAlignment::Nearest, Rml::ScrollBehavior::Instant});
}

bool Dialogs::pressKey(const SDL_KeyboardEvent & event)
{
    if (m_dialog_is_new || m_menu_is_new)
        update();
    Rml::Element * focus = m_context.GetFocusElement();
    const bool on_button = focus && focus->GetTagName() == "button";
    switch (event.key)
    {
    case SDLK_ESCAPE:
        if (m_is_menu)
            closeMenu();
        else if (const std::function<void()> cancel = m_cancel)
            cancel();
        return true;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
        if (event.repeat)
            return true;
        if (on_button)
            focus->Click();
        else if (const auto button = std::ranges::find_if(m_content.buttons, &DialogButton::is_default);
                 !m_is_menu && button != m_content.buttons.end())
            press(size_t(button - m_content.buttons.begin()));
        return true;
    default: break;
    }
    if (!m_is_menu)
        return false;
    switch (event.key)
    {
    case SDLK_DOWN: moveInMenu(1); break;
    case SDLK_UP: moveInMenu(-1); break;
    case SDLK_TAB: moveInMenu(event.mod & SDL_KMOD_SHIFT ? -1 : 1); break;
    case SDLK_SPACE: return false;
    default: break;
    }
    return true;
}

void Dialogs::update()
{
    if (!isOpen())
        return;
    if (m_is_dialog)
    {
        DialogContent described = m_describe(m_texts);
        m_cancel = std::move(described.cancel);
        Content content{.title = std::move(described.title),
            .lines = std::move(described.lines),
            .ending = std::move(described.ending),
            .problem = std::move(described.problem),
            .rows = std::move(described.rows),
            .buttons = std::move(described.buttons),
            .has_progress = described.progress.has_value(),
            .progress = std::format("{:.2f}%", described.progress.value_or(0.0f) * 100.0f),
            .has_input = m_input.has_value()};
        if (m_dialog_is_new || content != m_content)
        {
            m_content = std::move(content);
            m_model.DirtyAllVariables();
        }
        else
            m_content.buttons = std::move(content.buttons);
    }
    if (m_menu_is_new)
        m_model.DirtyAllVariables();
    if (m_dialog_is_new)
    {
        m_dialog_is_new = false;
        show();
        focusFirst();
    }
    if (m_menu_is_new)
    {
        m_menu_is_new = false;
        show();
        measureMenu();
    }
    if (m_is_menu)
        placeMenu();
}

void Dialogs::show()
{
    pullToFront();
    m_document->Show(Rml::ModalFlag::Modal, Rml::FocusFlag::Document);
    m_context.Update();
}

void Dialogs::focusFirst()
{
    if (m_input)
    {
        Rml::ElementFormControlInput * field = fieldOf(*m_document);
        field->SetValue(*m_input);
        field->Focus();
        field->Select();
        return;
    }
    const Rml::ElementList elements = buttons();
    for (size_t i = 0; i < std::min(elements.size(), m_content.buttons.size()); ++i)
        if (m_content.buttons[i].is_default)
            elements[i]->Focus(true);
}

void Dialogs::measureMenu()
{
    if (!m_is_list || !m_control)
        return;
    Rml::Element * menu = m_document->GetElementById("menu");
    menu->RemoveProperty(Rml::PropertyId::MaxHeight);
    menu->SetProperty(Rml::PropertyId::MinWidth, Rml::Property(std::max(m_control->GetBox().GetSize(Rml::BoxArea::Border).x,
        SMALLEST_LIST * m_context.GetDensityIndependentPixelRatio()), Rml::Unit::PX));
    m_context.Update();
    const Rml::Vector2f size = menu->GetBox().GetSize(Rml::BoxArea::Border);
    m_list_size = {size.x, std::min(size.y, LONGEST_LIST * m_context.GetDensityIndependentPixelRatio())};
    placeMenu();
    m_context.Update();
    if (Rml::Element * chosen = m_document->QuerySelector("#menu .on"))
        focusItem(*chosen);
}

void Dialogs::placeMenu()
{
    Rml::Element * menu = m_document->GetElementById("menu");
    const Rml::Vector2i window = m_context.GetDimensions();
    model::Point corner;
    if (m_is_list && m_control)
    {
        const Rml::Vector2f offset = m_control->GetAbsoluteOffset(Rml::BoxArea::Border);
        const Rml::Vector2f control = m_control->GetBox().GetSize(Rml::BoxArea::Border);
        const ListPlace place = placeList({offset.x, offset.y, control.x, control.y}, m_list_size, {window.x, window.y},
            LIST_GAP * m_context.GetDensityIndependentPixelRatio());
        menu->SetProperty(Rml::PropertyId::MaxHeight, Rml::Property(place.height, Rml::Unit::PX));
        corner = place.corner;
    }
    else
    {
        menu->RemoveProperty(Rml::PropertyId::MaxHeight);
        menu->RemoveProperty(Rml::PropertyId::MinWidth);
        const Rml::Vector2f size = menu->GetBox().GetSize(Rml::BoxArea::Border);
        corner = desktop::placeMenu(m_place, {size.x, size.y}, {window.x, window.y});
    }
    menu->SetProperty(Rml::PropertyId::Left, Rml::Property(std::round(corner.x), Rml::Unit::PX));
    menu->SetProperty(Rml::PropertyId::Top, Rml::Property(std::round(corner.y), Rml::Unit::PX));
}
}
