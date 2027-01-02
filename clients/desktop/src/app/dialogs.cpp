#include "app/dialogs.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Event.h>
#include "app/key_press.h"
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
constexpr float LONGEST_LIST_FOR_FINGERS = 640.0f; /// dp
constexpr float LONGEST_LIST = 320.0f;
constexpr float LIST_GAP = 5.0f;
constexpr size_t ROW_HEIGHT = 22; /// dp, of a DialogList, as in dialogs.rcss
constexpr size_t VISIBLE_ROWS = 8;
constexpr size_t SPARE_ROWS = 8; /// above and below, for scrolling
constexpr size_t MOST_ROWS = 24; /// of a tall list
constexpr float LARGEST_DIALOG = 0.92f; /// of the window, as in dialogs.rcss
constexpr float AROUND_LIST = 146.0f; /// dp, the title, the buttons and the title of the list
constexpr float COUNT_HEIGHT = 25.0f; /// dp, of a row above the list
constexpr float TILES_MARGIN = 28.0f; /// dp, on both sides together, with the scroll bar

Rml::ElementFormControlInput * fieldOf(Rml::ElementDocument & document)
{
    return rmlui_dynamic_cast<Rml::ElementFormControlInput *>(document.GetElementById("answer"));
}
}

std::unique_ptr<Dialogs> Dialogs::create(Rml::Context & context, gpu::Graphics & graphics, const Texts & texts)
{
    std::unique_ptr<Dialogs> dialogs(new Dialogs(context, texts));
    return dialogs->start(graphics) ? std::move(dialogs) : nullptr;
}

Dialogs::Dialogs(Rml::Context & context, const Texts & texts) :
    m_context(context), m_texts(texts)
{
}

Dialogs::~Dialogs()
{
    m_tiles.reset();
    if (m_document)
        m_document->Close();
    m_context.RemoveDataModel(MODEL);
}

bool Dialogs::start(gpu::Graphics & graphics)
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
        row.RegisterMember("note", &DialogRow::note);
        row.RegisterMember("has_check", &DialogRow::has_check);
        row.RegisterMember("is_on", &DialogRow::is_on);
        row.RegisterMember("is_partly", &DialogRow::is_partly);
        row.RegisterMember("can_open", &DialogRow::can_open);
        row.RegisterMember("is_open", &DialogRow::is_open);
        row.RegisterMember("is_heading", &DialogRow::is_heading);
        row.RegisterMember("is_current", &DialogRow::is_current);
        row.RegisterMember("is_changed", &DialogRow::is_changed);
        row.RegisterMember("space", &DialogRow::space);
    }
    constructor.RegisterArray<std::vector<DialogRow>>();
    if (auto field = constructor.RegisterStruct<Field>())
    {
        field.RegisterMember("label", &Field::label);
        field.RegisterMember("note", &Field::note);
        field.RegisterMember("value", &Field::value);
        field.RegisterMember("choice", &Field::choice);
        field.RegisterMember("text", &Field::text);
        field.RegisterMember("ending", &Field::ending);
        field.RegisterMember("number", &Field::number);
        field.RegisterMember("has_list", &Field::has_list);
        field.RegisterMember("has_text", &Field::has_text);
        field.RegisterMember("has_slider", &Field::has_slider);
        field.RegisterMember("has_switch", &Field::has_switch);
        field.RegisterMember("is_on", &Field::is_on);
        field.RegisterMember("is_long", &Field::is_long);
        field.RegisterMember("button", &Field::button);
    }
    constructor.RegisterArray<std::vector<Field>>();
    if (auto button = constructor.RegisterStruct<DialogButton>())
    {
        button.RegisterMember("label", &DialogButton::label);
        button.RegisterMember("is_default", &DialogButton::is_default);
        button.RegisterMember("is_enabled", &DialogButton::is_enabled);
    }
    constructor.RegisterArray<std::vector<DialogButton>>();
    if (auto tab = constructor.RegisterStruct<DialogTab>())
    {
        tab.RegisterMember("label", &DialogTab::label);
        tab.RegisterMember("is_on", &DialogTab::is_on);
    }
    constructor.RegisterArray<std::vector<DialogTab>>();
    if (auto item = constructor.RegisterStruct<MenuItem>())
    {
        item.RegisterMember("label", &MenuItem::label);
        item.RegisterMember("keys", &MenuItem::keys);
        item.RegisterMember("starts_group", &MenuItem::starts_group);
        item.RegisterMember("is_chosen", &MenuItem::is_chosen);
        item.RegisterMember("is_enabled", &MenuItem::is_enabled);
        item.RegisterMember("is_undone", &MenuItem::is_undone);
    }
    constructor.RegisterArray<std::vector<MenuItem>>();
    constructor.Bind("title", &m_content.title);
    constructor.Bind("is_wide", &m_content.is_wide);
    constructor.Bind("lines", &m_content.lines);
    constructor.Bind("fields", &m_content.fields);
    constructor.Bind("ending", &m_content.ending);
    constructor.Bind("problem", &m_content.problem);
    constructor.Bind("rows", &m_content.rows);
    constructor.Bind("has_list", &m_content.has_list);
    constructor.Bind("list_title", &m_content.list_title);
    constructor.Bind("list_height", &m_content.list_height);
    constructor.Bind("space_above", &m_content.space_above);
    constructor.Bind("space_below", &m_content.space_below);
    constructor.Bind("list", &m_content.list);
    constructor.Bind("has_notes", &m_content.has_notes);
    constructor.Bind("has_checks", &m_content.has_checks);
    constructor.Bind("has_tiles", &m_content.has_tiles);
    constructor.Bind("tabs", &m_content.tabs);
    constructor.Bind("buttons", &m_content.buttons);
    constructor.Bind("has_progress", &m_content.has_progress);
    constructor.Bind("progress", &m_content.progress);
    constructor.Bind("has_pictures", &m_content.has_pictures);
    constructor.Bind("upper_picture", &m_content.upper_picture);
    constructor.Bind("lower_picture", &m_content.lower_picture);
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
    bind("open_tab", &Dialogs::openTab);
    bind("choose", &Dialogs::choose);
    bind("toggle", &Dialogs::toggle);
    bind("press_field", &Dialogs::pressField);
    bind("press_row", &Dialogs::pressRow);
    using Arguments = Rml::VariantList;
    constructor.BindEventCallback("toggle_row", [this](Rml::DataModelHandle, Rml::Event & event, const Arguments & arguments) {
        event.StopPropagation();
        toggleRow(size_t(arguments.front().Get<int>()), event.GetParameter("shift_key", 0) != 0);
    });
    constructor.BindEventCallback("open_field", [this](Rml::DataModelHandle, Rml::Event & event, const Arguments & arguments) {
        openField(size_t(arguments.front().Get<int>()), *event.GetCurrentElement());
    });
    constructor.BindEventCallback("enter", [this](Rml::DataModelHandle, Rml::Event & event, const Arguments & arguments) {
        const size_t field = size_t(arguments.front().Get<int>());
        if (field < m_fields.size() && m_fields[field].enter)
            m_fields[field].enter(event.GetParameter<Rml::String>("value", ""));
    });
    constructor.BindEventCallback("slide", [this](Rml::DataModelHandle, Rml::Event & event, const Arguments & arguments) {
        const size_t field = size_t(arguments.front().Get<int>());
        if (field < m_fields.size() && m_fields[field].slide)
            m_fields[field].slide(int(std::lround(event.GetParameter("value", 0.0f))));
    });
    constructor.BindEventCallback("press_outside", [this](Rml::DataModelHandle, Rml::Event & event, const Rml::VariantList &) {
        if (event.GetTargetElement() == event.GetCurrentElement())
            closeMenu();
    });
    m_model = constructor.GetModelHandle();
    const std::optional<std::string> rml = readFile(programFolder() / FILE_NAME);
    m_document = rml ? m_context.LoadDocumentFromMemory(*rml, FILE_NAME) : nullptr;
    Rml::Element * tiles = m_document ? m_document->GetElementById("tiles") : nullptr;
    if (!tiles || !fieldOf(*m_document) || !m_document->GetElementById("menu"))
        return false;
    m_tiles = std::make_unique<DialogTiles>(*tiles, graphics.thumbnails());
    m_upper_picture = attachPicture("upper-picture", graphics.picture(gpu::PictureSide::DialogUpper));
    m_lower_picture = attachPicture("lower-picture", graphics.picture(gpu::PictureSide::DialogLower));
    return m_upper_picture && m_lower_picture;
}

PhotoElement * Dialogs::attachPicture(const std::string & id, const gpu::UiTexture & texture)
{
    auto * element = rmlui_dynamic_cast<PhotoElement *>(m_document->GetElementById(id));
    if (element)
        element->attach(texture, texture);
    return element;
}

void Dialogs::showPicture(PhotoElement & element, model::Size size)
{
    element.SetClass("empty", size == model::Size());
    element.fit(size);
}

void Dialogs::show(DescribeDialog describe, std::optional<std::string> input)
{
    closeMenu();
    dropPictures();
    m_describe = std::move(describe);
    m_told = nullptr;
    m_input = std::move(input);
    m_is_dialog = true;
    m_dialog_is_new = true;
    ++m_number;
}

void Dialogs::tell(Message problem)
{
    m_told = std::move(problem);
}

void Dialogs::openMenu(std::vector<MenuItem> items)
{
    closeMenu();
    m_told = nullptr;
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

void Dialogs::useLargeTargets(bool is_for_fingers)
{
    m_document->SetClass("touch", is_for_fingers);
}

void Dialogs::setForFingers(bool is_for_fingers)
{
    m_document->SetClass("fingers", is_for_fingers);
}

void Dialogs::showList(Rml::Element & control, std::vector<MenuItem> items)
{
    openMenu(std::move(items));
    m_is_list = true;
    m_control = ElementPointer(control);
    m_opened_by_key = control.IsPseudoClassSet("focus-visible");
    control.SetClass(OPEN, true);
}

void Dialogs::showLiveList(Rml::Element & control, std::function<std::vector<MenuItem>()> describe)
{
    showList(control, describe());
    m_describe_items = std::move(describe);
}

void Dialogs::closeMenu()
{
    if (!m_is_menu)
        return;
    m_is_menu = false;
    m_describe_items = nullptr;
    m_menu_is_new = false;
    m_model.DirtyVariable("is_menu");
    if (!m_is_dialog)
        m_document->Hide();
    if (m_control)
    {
        m_control->SetClass(OPEN, false);
        m_control->Focus(m_opened_by_key);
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
    m_fields.clear();
    m_toggle_row = nullptr;
    m_toggle_to_row = nullptr;
    m_open_row = nullptr;
    m_move_row = nullptr;
    m_catch_key = nullptr;
    dropPictures();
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

void Dialogs::openTab(size_t tab)
{
    if (tab >= m_content.tabs.size())
        return;
    const std::function<void()> action = m_content.tabs[tab].action;
    action();
}

void Dialogs::choose(size_t item)
{
    if (!m_is_menu || item >= m_items.size() || !m_items[item].is_enabled)
        return;
    const std::function<void()> action = m_items[item].action;
    if (!m_describe_items)
        closeMenu();
    action();
}

void Dialogs::toggle(size_t field)
{
    if (field < m_fields.size() && m_fields[field].toggle)
        m_fields[field].toggle(!m_fields[field].is_on);
}

void Dialogs::pressField(size_t field)
{
    if (field >= m_fields.size() || !m_fields[field].press)
        return;
    const std::function<void()> press = m_fields[field].press;
    press();
}

void Dialogs::toggleRow(size_t row, bool with_shift)
{
    const auto & toggle = with_shift && m_toggle_to_row ? m_toggle_to_row : m_toggle_row;
    if (row < m_content.list.size() && m_content.list[row].has_check && toggle)
        toggle(size_t(m_content.list_start) + row);
}

void Dialogs::pressRow(size_t row)
{
    if (row < m_content.list.size() && m_content.list[row].can_open && m_open_row)
        m_open_row(size_t(m_content.list_start) + row);
    else
        toggleRow(row);
}

void Dialogs::addPicture(size_t picture, std::optional<Thumbnail> thumbnail)
{
    m_tiles->add(picture, std::move(thumbnail));
}

void Dialogs::dropPictures()
{
    m_tiles->clear();
}

size_t Dialogs::missingPictures() const
{
    return m_tiles->missing();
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
    if (const auto catch_key = m_catch_key; catch_key && !m_is_menu && catch_key(keyPressOf(event)))
        return true;
    Rml::Element * focus = m_context.GetFocusElement();
    // After a click on a list Enter still belongs to the default button.
    const bool on_button = focus && focus->GetTagName() == "button" && focus->IsPseudoClassSet("focus-visible");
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
        else if (!m_is_menu && m_move_row && m_current_row)
        {
            if (const std::function<void(size_t)> open = m_open_row)
                open(*m_current_row);
        }
        else if (const auto button = std::ranges::find_if(m_content.buttons, &DialogButton::is_default);
                 !m_is_menu && button != m_content.buttons.end())
            press(size_t(button - m_content.buttons.begin()));
        return true;
    default: break;
    }
    if (!m_is_menu && m_content.has_list && (event.key == SDLK_PAGEUP || event.key == SDLK_PAGEDOWN))
    {
        scrollList(event.key == SDLK_PAGEUP ? -1 : 1);
        return true;
    }
    if (!m_is_menu && m_move_row && (event.key == SDLK_UP || event.key == SDLK_DOWN))
    {
        const std::function<void(int)> move = m_move_row;
        move(event.key == SDLK_UP ? -1 : 1);
        return true;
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
        m_fields = std::move(described.fields);
        m_toggle_row = described.list ? described.list->toggle : nullptr;
        m_toggle_to_row = described.list ? described.list->toggle_to : nullptr;
        m_open_row = described.list ? described.list->open : nullptr;
        m_move_row = described.list ? described.list->move : nullptr;
        if (described.catch_key && !m_catch_key)
            m_document->Focus();
        m_catch_key = std::move(described.catch_key);
        const bool is_other_page = described.tabs != m_content.tabs;
        if (is_other_page)
            m_document->GetElementById("list")->SetScrollTop(0.0f);
        if (const auto current = described.list ? described.list->current : std::nullopt; current != m_current_row)
        {
            m_current_row = current;
            if (current && !is_other_page)
                scrollToRow(*current);
        }
        m_blocks.clear();
        Content content{.title = std::move(described.title),
            .is_wide = described.is_wide,
            .lines = std::move(described.lines),
            .fields = describe(m_fields),
            .ending = std::move(described.ending),
            .problem = described.problem.empty() && m_told ? m_told(m_texts) : std::move(described.problem),
            .rows = std::move(described.rows),
            .buttons = std::move(described.buttons),
            .has_progress = described.progress.has_value(),
            .progress = std::format("{:.2f}%", described.progress.value_or(0.0f) * 100.0f),
            .has_pictures = described.pictures.has_value(),
            .has_input = m_input.has_value(),
            .tabs = std::move(described.tabs)};
        if (described.list)
            describe(*described.list, content);
        if (described.pictures)
        {
            content.upper_picture = std::move(described.pictures->upper.label);
            content.lower_picture = std::move(described.pictures->lower.label);
            showPicture(*m_upper_picture, described.pictures->upper.size);
            showPicture(*m_lower_picture, described.pictures->lower.size);
        }
        if (m_dialog_is_new || content != m_content)
        {
            size_t new_text = 0;
            while (new_text < content.fields.size() && !(content.fields[new_text].has_text && !m_dialog_is_new &&
                new_text < m_content.fields.size() && !m_content.fields[new_text].has_text))
                ++new_text;
            m_content = std::move(content);
            m_model.DirtyAllVariables();
            if (new_text < m_content.fields.size())
            {
                m_context.Update();
                textOf(new_text)->Focus();
            }
        }
        else
        {
            m_content.buttons = std::move(content.buttons);
            m_content.tabs = std::move(content.tabs);
        }
        if (m_content.has_tiles && !m_dialog_is_new)
        {
            Rml::Element * list = m_document->GetElementById("list");
            m_tiles->show(*described.list, m_blocks, list->GetScrollTop(), list->GetClientHeight());
        }
    }
    if (m_menu_is_new)
        m_model.DirtyAllVariables();
    else if (m_describe_items)
        refreshItems();
    if (m_dialog_is_new)
    {
        m_dialog_is_new = false;
        show();
        m_document->GetElementById("list")->SetScrollTop(0.0f);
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

std::vector<Dialogs::Field> Dialogs::describe(const std::vector<DialogField> & fields)
{
    std::vector<Field> described;
    for (const DialogField & field : fields)
        described.push_back({field.label, field.note, field.value, field.choice, field.text, field.ending, field.number,
            bool(field.list), bool(field.enter), bool(field.slide), bool(field.toggle), field.is_on, field.is_long,
            field.press ? field.button : std::string()});
    return described;
}

float Dialogs::rowHeight() const
{
    return float(ROW_HEIGHT) * m_context.GetDensityIndependentPixelRatio();
}

size_t Dialogs::roomForRows(const Content & content) const
{
    const float window = float(m_context.GetDimensions().y) / m_context.GetDensityIndependentPixelRatio();
    const float room = window * LARGEST_DIALOG - AROUND_LIST - float(content.rows.size()) * COUNT_HEIGHT;
    return std::clamp(size_t(std::max(room, 0.0f)) / ROW_HEIGHT, VISIBLE_ROWS, MOST_ROWS);
}

void Dialogs::describe(const DialogList & list, Content & content)
{
    const auto height = [](float pixels) { return std::format("{:.2f}px", pixels); };
    Rml::Element & element = *m_document->GetElementById("list");
    const float dp = m_context.GetDensityIndependentPixelRatio(), row_height = rowHeight();
    const float width = element.GetBox().GetSize(Rml::BoxArea::Padding).x - TILES_MARGIN * dp;
    const bool fills_page = !content.tabs.empty();
    const size_t most = fills_page ? MOST_ROWS : list.is_tall ? roomForRows(content) : std::min(list.most, VISIBLE_ROWS);
    const float start = (m_dialog_is_new ? 0.0f : element.GetScrollTop()) - float(SPARE_ROWS) * row_height;
    const float end = start + float(std::max(most, VISIBLE_ROWS) + 2 * SPARE_ROWS) * row_height;
    content.has_list = true;
    content.list_title = list.title;
    content.list_height = fills_page ? "0dp" : std::to_string(most * ROW_HEIGHT) + "dp"; // the page gives it the rest
    content.has_tiles = bool(list.tiles);
    float top = 0.0f, above = 0.0f, below = 0.0f;
    for (size_t i = 0; i < list.count; ++i)
    {
        const size_t tiles = list.tiles && width > 0.0f ? list.tiles(i) : 0;
        const Grid grid = tiles > 0 ? DialogTiles::fit(tiles, width, dp) : Grid();
        const float space = tiles > 0 ? grid.height() + 2.0f * grid.gap : 0.0f;
        const float bottom = top + row_height + space;
        if (bottom <= start)
            above = bottom;
        else if (top >= end)
            below += row_height + space;
        else
        {
            if (content.list.empty())
                content.list_start = int(i);
            content.list.push_back(list.row(i));
            content.list.back().space = height(space);
            content.list.back().is_current = list.current == i;
            if (tiles > 0)
                m_blocks.push_back({i, top + row_height + grid.gap, grid});
        }
        top = bottom;
    }
    content.space_above = height(above);
    content.space_below = height(below);
    content.has_notes = std::ranges::any_of(content.list, [](const DialogRow & row) { return !row.note.empty(); });
    content.has_checks = content.has_tiles || std::ranges::any_of(content.list, &DialogRow::has_check);
}

void Dialogs::scrollList(int pages)
{
    Rml::Element * list = m_document->GetElementById("list");
    list->SetScrollTop(list->GetScrollTop() + float(pages) * list->GetClientHeight());
}

void Dialogs::scrollToRow(size_t row)
{
    Rml::Element * list = m_document->GetElementById("list");
    const float height = rowHeight(), top = float(row) * height;
    const float highest = top + height - list->GetClientHeight();
    const float lowest = row > 1 ? top : 0.0f; // with the heading of the first row
    if (list->GetScrollTop() > lowest)
        list->SetScrollTop(lowest);
    else if (list->GetScrollTop() < highest)
        list->SetScrollTop(highest);
}

Rml::Element * Dialogs::textOf(size_t field) const
{
    return m_document->QuerySelector(std::format(".setting[field=\"{}\"] input.text", field));
}

void Dialogs::openField(size_t field, Rml::Element & button)
{
    if (field < m_fields.size() && m_fields[field].list)
        showList(button, m_fields[field].list());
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
    const auto text = std::ranges::find_if(m_content.fields, &Field::is_long);
    if (text != m_content.fields.end())
    {
        textOf(size_t(text - m_content.fields.begin()))->Focus();
        return;
    }
    const Rml::ElementList elements = buttons();
    for (size_t i = 0; i < std::min(elements.size(), m_content.buttons.size()); ++i)
        if (m_content.buttons[i].is_default)
            elements[i]->Focus(true);
}

void Dialogs::refreshItems()
{
    std::vector<MenuItem> items = m_describe_items();
    if (std::ranges::equal(items, m_items, &MenuItem::looksLike))
        return;
    const bool is_other_list = items.size() != m_items.size();
    m_items = std::move(items);
    m_model.DirtyVariable("items");
    if (is_other_list)
        measureMenu();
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
    const float longest = m_document->IsClassSet("touch") ? LONGEST_LIST_FOR_FINGERS : LONGEST_LIST;
    m_list_size = {size.x, std::min(size.y, longest * m_context.GetDensityIndependentPixelRatio())};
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
        menu->SetProperty(Rml::PropertyId::MaxHeight, Rml::Property(float(window.y), Rml::Unit::PX));
        menu->RemoveProperty(Rml::PropertyId::MinWidth);
        const Rml::Vector2f size = menu->GetBox().GetSize(Rml::BoxArea::Border);
        corner = desktop::placeMenu(m_place, {size.x, size.y}, {window.x, window.y});
    }
    menu->SetProperty(Rml::PropertyId::Left, Rml::Property(std::round(corner.x), Rml::Unit::PX));
    menu->SetProperty(Rml::PropertyId::Top, Rml::Property(std::round(corner.y), Rml::Unit::PX));
}
}
