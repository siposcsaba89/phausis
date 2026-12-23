#include "app/dialogs.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/StringUtilities.h>
#include "app/resources.h"
#include "logic/popup.h"

namespace desktop
{
namespace
{
constexpr const char * FILE_NAME = "ui/dialogs.rml";
constexpr const char * MODEL = "dialogs";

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
    constructor.RegisterTransformFunc("rml", [](const Rml::VariantList & arguments) {
        return Rml::Variant(Rml::StringUtilities::EncodeRml(arguments.front().Get<Rml::String>()));
    });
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
    constructor.Bind("items", &m_content.items);
    constructor.Bind("is_menu", &m_content.is_menu);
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
        if (m_content.is_menu && event.GetTargetElement() == event.GetCurrentElement())
            close();
    });
    m_model = constructor.GetModelHandle();
    const std::optional<std::string> rml = readFile(programFolder() / FILE_NAME);
    m_document = rml ? m_context.LoadDocumentFromMemory(*rml, FILE_NAME) : nullptr;
    return m_document && fieldOf(*m_document) && m_document->GetElementById("menu");
}

void Dialogs::open()
{
    m_is_open = true;
    m_is_new = true;
    ++m_number;
}

void Dialogs::show(DescribeDialog describe, std::optional<std::string> input)
{
    m_describe = std::move(describe);
    m_input = std::move(input);
    m_content.items.clear();
    open();
}

void Dialogs::showMenu(std::vector<MenuItem> items, model::Point place)
{
    m_describe = nullptr;
    m_cancel = nullptr;
    m_input.reset();
    m_content = {.items = std::move(items), .is_menu = true};
    m_place = place;
    open();
}

void Dialogs::close()
{
    if (!m_is_open)
        return;
    m_is_open = false;
    m_is_new = false;
    m_describe = nullptr;
    m_cancel = nullptr;
    ++m_number;
    m_document->Hide();
}

bool Dialogs::isOpen() const
{
    return m_is_open;
}

bool Dialogs::isMenu() const
{
    return m_is_open && m_content.is_menu;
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
    if (!isMenu() || item >= m_content.items.size())
        return;
    const std::function<void()> action = m_content.items[item].action;
    close();
    action();
}

Rml::ElementList Dialogs::buttons() const
{
    Rml::ElementList elements;
    m_document->QuerySelectorAll(elements, m_content.is_menu ? "#menu button" : ".dialog-buttons button");
    return elements;
}

void Dialogs::moveInMenu(int step)
{
    const Rml::ElementList items = buttons();
    if (items.empty())
        return;
    const auto current = std::ranges::find(items, m_context.GetFocusElement());
    const int count = int(items.size());
    const int index = current == items.end() ? (step > 0 ? 0 : count - 1) :
        (int(current - items.begin()) + step + count) % count;
    items[size_t(index)]->Focus(true);
}

bool Dialogs::pressKey(const SDL_KeyboardEvent & event)
{
    if (m_is_new)
        update();
    Rml::Element * focus = m_context.GetFocusElement();
    const bool on_button = focus && focus->GetTagName() == "button";
    switch (event.key)
    {
    case SDLK_ESCAPE:
        if (isMenu())
            close();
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
                 !isMenu() && button != m_content.buttons.end())
            press(size_t(button - m_content.buttons.begin()));
        return true;
    default: break;
    }
    if (!isMenu())
        return false;
    switch (event.key)
    {
    case SDLK_DOWN: moveInMenu(1); break;
    case SDLK_UP: moveInMenu(-1); break;
    case SDLK_SPACE: return false;
    default: break;
    }
    return true;
}

void Dialogs::update()
{
    if (!m_is_open)
        return;
    if (m_describe)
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
        if (m_is_new || content != m_content)
        {
            m_content = std::move(content);
            m_model.DirtyAllVariables();
        }
        else
            m_content.buttons = std::move(content.buttons);
    }
    else if (m_is_new)
        m_model.DirtyAllVariables();
    if (m_is_new)
    {
        m_is_new = false;
        pullToFront();
        m_document->Show(Rml::ModalFlag::Modal, Rml::FocusFlag::Document);
        m_context.Update();
        focusFirst();
    }
    if (isMenu())
        placeMenu();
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

void Dialogs::placeMenu()
{
    Rml::Element * menu = m_document->GetElementById("menu");
    const Rml::Vector2f size = menu->GetBox().GetSize(Rml::BoxArea::Border);
    const Rml::Vector2i window = m_context.GetDimensions();
    const model::Point point = desktop::placeMenu(m_place, {size.x, size.y}, {window.x, window.y});
    menu->SetProperty(Rml::PropertyId::Left, Rml::Property(std::round(point.x), Rml::Unit::PX));
    menu->SetProperty(Rml::PropertyId::Top, Rml::Property(std::round(point.y), Rml::Unit::PX));
}
}
