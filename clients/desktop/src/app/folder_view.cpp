#include "app/folder_view.h"

#include <algorithm>
#include <cmath>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/StringUtilities.h>
#include <core/file_system.h>

namespace desktop
{
namespace
{
constexpr float MOST_STEPS = 0.4f; /// of the panel, so that something is left for the name
constexpr float MOST_OF_WINDOW = 0.4f;

Rml::ElementText * textIn(Rml::Element * parent)
{
    return rmlui_dynamic_cast<Rml::ElementText *>(parent->AppendChild(parent->GetOwnerDocument()->CreateTextNode("")));
}

void setPixels(Rml::Element & element, Rml::PropertyId property, float value)
{
    element.SetProperty(property, Rml::Property(value, Rml::Unit::PX));
}

bool isInside(const Rml::Element * element, const Rml::Element * around)
{
    while (element && element != around)
        element = element->GetParentNode();
    return element;
}

std::string tipText(const Texts & texts, const FolderRow & row, bool is_cut)
{
    const std::string text = row.kind == FolderRow::Kind::Folder ? row.label : core::toUtf8(row.path);
    if (row.is_unreadable)
        return row.kind == FolderRow::Kind::Folder ? texts("folders.unreadable", {{"name", text}}) :
            texts("folders.missing", {{"folder", text}});
    return is_cut || row.kind != FolderRow::Kind::Folder ? text : std::string();
}
}

FolderView::FolderView(Rml::ElementDocument & document, const Texts & texts, Events events) :
    m_document(document),
    m_texts(texts),
    m_events(std::move(events)),
    m_panel(document.GetElementById("folders")),
    m_viewport(document.GetElementById("tree")),
    m_content(m_viewport->QuerySelector(".rows")),
    m_edge(document.GetElementById("folders-edge")),
    m_tip(document.GetElementById("folder-tip")),
    m_tip_text(textIn(m_tip->GetFirstChild()))
{
    m_pattern = m_content->RemoveChild(m_content->GetFirstChild());
    m_normal_row = m_viewport->GetAttribute<float>("row_height", m_normal_row);
    m_step = m_viewport->GetAttribute<float>("step", m_step);
    m_fixed_width = m_viewport->GetAttribute<float>("panel_width", m_fixed_width);
    for (const Rml::EventId event : {Rml::EventId::Click, Rml::EventId::Dblclick})
        m_viewport->AddEventListener(event, this);
    for (const Rml::EventId event : {Rml::EventId::Drag, Rml::EventId::Dblclick})
        m_edge->AddEventListener(event, this);
}

FolderView::~FolderView()
{
    for (const Rml::EventId event : {Rml::EventId::Click, Rml::EventId::Dblclick})
        m_viewport->RemoveEventListener(event, this);
    for (const Rml::EventId event : {Rml::EventId::Drag, Rml::EventId::Dblclick})
        m_edge->RemoveEventListener(event, this);
}

float FolderView::dp() const
{
    return m_document.GetContext()->GetDensityIndependentPixelRatio();
}

void FolderView::setWidth(float width)
{
    if (m_fixed_width > 0.0f)
    {
        m_width = m_fixed_width;
        return;
    }
    const float window = float(m_document.GetContext()->GetDimensions().x) / dp();
    width = std::round(std::clamp(width, SMALLEST_WIDTH, std::max(SMALLEST_WIDTH, window * MOST_OF_WINDOW)));
    if (std::exchange(m_width, width) != width)
        m_panel->SetProperty(Rml::PropertyId::Width, Rml::Property(width, Rml::Unit::DP));
}

bool FolderView::sync(FolderTree & tree)
{
    const float page = m_viewport->GetClientHeight();
    if (page <= 0.0f)
        return false;
    const int count = int(tree.rows().size());
    const float height = std::round(m_normal_row * dp());
    const bool new_height = std::exchange(m_row_height, height) != height;
    if (std::exchange(m_count, count) != count || new_height)
    {
        setPixels(*m_content, Rml::PropertyId::Height, height * float(count));
        m_document.UpdateDocument();
    }
    if (m_scroll_to)
        m_viewport->SetScrollTop(*std::exchange(m_scroll_to, std::nullopt));
    if (std::exchange(m_number, tree.number()) != tree.number() && m_viewport->GetScrollTop() > 0.0f)
        if (const auto same = std::ranges::find_if(tree.rows(), [&](const FolderRow & row) {
            return row.kind == m_top_row.kind && row.path == m_top_row.path && row.label == m_top_row.label;
        }); same != tree.rows().end())
            m_viewport->SetScrollTop(m_viewport->GetScrollTop() +
                height * float(int(same - tree.rows().begin()) - m_top_index));
    if (const std::optional<int> wanted = tree.takeRowToSee(); wanted && *wanted >= 0)
    {
        const bool has_title = *wanted > 0 && tree.rows()[size_t(*wanted) - 1].kind == FolderRow::Kind::Title;
        const float top = m_viewport->GetScrollTop();
        const float row = height * float(*wanted - (has_title ? 1 : 0));
        if (row < top)
            m_viewport->SetScrollTop(row - (hasFocus() ? 0.0f : page * 0.3f));
        else if (height * float(*wanted + 1) > top + page)
            m_viewport->SetScrollTop(height * float(*wanted + 1) - page * (hasFocus() ? 1.0f : 0.7f));
    }

    const float top = std::min(m_viewport->GetScrollTop(), std::max(0.0f, height * float(count) - page));
    const int first = std::clamp(int(top / height), 0, count);
    const int last = std::clamp(int(std::ceil((top + page) / height)), first, count);
    if (first < count)
    {
        m_top_row = tree.rows()[size_t(first)];
        m_top_index = first;
    }
    const size_t wanted = size_t(std::ceil(page / height)) + 1;
    if (new_height)
        for (Row & row : m_rows)
            row.number = 0;
    while (m_rows.size() > wanted)
    {
        m_content->RemoveChild(m_rows.back().root);
        m_rows.pop_back();
    }
    while (m_rows.size() < wanted)
        m_rows.push_back(createRow());
    std::vector<bool> is_used(m_rows.size());
    for (int index = first; index < last; ++index)
    {
        const size_t place = size_t(index) % m_rows.size();
        Row & row = m_rows[place];
        is_used[place] = true;
        if (row.index == index && row.number == tree.number())
            continue;
        row.index = index;
        row.number = tree.number();
        fill(row, tree.rows()[size_t(index)]);
        row.root->SetClass("cursor", index == tree.cursor());
    }
    for (size_t i = 0; i < m_rows.size(); ++i)
        if (!is_used[i] && std::exchange(m_rows[i].index, -1) >= 0)
            m_rows[i].root->SetProperty(Rml::PropertyId::Visibility, Rml::Property(Rml::Style::Visibility::Hidden));
    m_viewport->SetClass("fits", height * float(count) <= page + 0.5f);
    m_viewport->SetClass("keys", hasFocus());
    showTip(tree);
    return true;
}

FolderView::Row FolderView::createRow()
{
    Row row;
    row.root = m_content->AppendChild(m_pattern->Clone());
    row.arrow = row.root->QuerySelector(".arrow icon");
    row.icon = row.root->QuerySelector("icon.kind");
    row.label = row.root->QuerySelector(".label");
    row.text = textIn(row.label);
    row.root->SetProperty(Rml::PropertyId::Visibility, Rml::Property(Rml::Style::Visibility::Hidden));
    return row;
}

void FolderView::fill(Row & row, const FolderRow & content)
{
    using Kind = FolderRow::Kind;
    row.root->SetProperty(Rml::PropertyId::Visibility, Rml::Property(Rml::Style::Visibility::Visible));
    setPixels(*row.root, Rml::PropertyId::Top, m_row_height * float(row.index));
    setPixels(*row.root, Rml::PropertyId::PaddingLeft,
        std::round(std::min(m_step * float(content.depth), m_width * MOST_STEPS) * dp()));
    if (const std::string label = Rml::StringUtilities::EncodeRml(content.kind == Kind::Title ? m_texts(content.label) :
        content.label); row.text->GetText() != label)
        row.text->SetText(label);
    row.root->SetClass("title", content.kind == Kind::Title);
    row.root->SetClass("shortcut", content.kind == Kind::Favourite || content.kind == Kind::Recent);
    row.root->SetClass("can-open", content.can_open);
    row.root->SetClass("loading", content.is_loading);
    row.root->SetClass("unreadable", content.is_unreadable);
    row.root->SetClass("shown", content.is_shown);
    row.root->SetClass("favourite", content.is_favourite);
    const auto set_icon = [](Rml::Element * icon, const char * name) {
        if (icon->GetAttribute<Rml::String>("name", "") != name)
            icon->SetAttribute("name", name);
    };
    set_icon(row.arrow, content.is_open ? "down" : "next");
    set_icon(row.icon, content.is_unreadable ? "blocked" :
        content.kind == Kind::Folder && !content.path.has_relative_path() ? "drive" : "open");
}

void FolderView::showTip(const FolderTree & tree)
{
    const Rml::Element * hovered = m_document.GetContext()->GetHoverElement();
    const int index = rowOf(hovered);
    std::string text;
    if (index >= 0 && index < int(tree.rows().size()) && tree.rows()[size_t(index)].kind != FolderRow::Kind::Title)
    {
        const Row & row = m_rows[size_t(index) % m_rows.size()];
        text = tipText(m_texts, tree.rows()[size_t(index)], row.label->GetScrollWidth() > row.label->GetClientWidth() + 0.5f);
        const float top = row.root->GetAbsoluteOffset(Rml::BoxArea::Border).y + m_row_height -
            m_panel->GetAbsoluteOffset(Rml::BoxArea::Border).y;
        if (!text.empty())
            setPixels(*m_tip, Rml::PropertyId::Top, std::round(top));
    }
    text = Rml::StringUtilities::EncodeRml(text);
    if (!text.empty() && m_tip_text->GetText() != text)
        m_tip_text->SetText(text);
    m_tip->SetClass("on", !text.empty());
}

int FolderView::rowOf(const Rml::Element * element) const
{
    for (; element && element != m_content; element = element->GetParentNode())
    {
        const auto row = std::ranges::find(m_rows, element, &Row::root);
        if (row != m_rows.end())
            return row->index;
    }
    return -1;
}

int FolderView::rowsOnPage() const
{
    return std::max(1, int(m_viewport->GetClientHeight() / std::max(1.0f, m_row_height)) - 1);
}

size_t FolderView::elements() const
{
    return m_rows.size();
}

float FolderView::scrollPosition() const
{
    return m_viewport->GetScrollTop();
}

void FolderView::scrollTo(float position)
{
    m_scroll_to = position;
}

int FolderView::rowAt(const Rml::Element * element) const
{
    return isInside(element, m_content) ? rowOf(element) : -1;
}

Rml::Element * FolderView::elementOf(int row) const
{
    const auto visible = std::ranges::find(m_rows, row, &Row::index);
    return row >= 0 && visible != m_rows.end() ? visible->root : nullptr;
}

bool FolderView::hasFocus() const
{
    return isInside(m_document.GetContext()->GetFocusElement(), m_viewport);
}

void FolderView::focus()
{
    m_viewport->Focus();
}

void FolderView::leave()
{
    if (hasFocus())
        m_document.Focus();
}

void FolderView::ProcessEvent(Rml::Event & event)
{
    if (event.GetCurrentElement() == m_edge)
    {
        const float left = m_panel->GetAbsoluteOffset(Rml::BoxArea::Border).x;
        m_events.resize(event == Rml::EventId::Dblclick ? NORMAL_WIDTH :
            std::clamp((event.GetParameter("mouse_x", 0.0f) - left) / dp(), SMALLEST_WIDTH, LARGEST_WIDTH));
        return;
    }
    const Rml::Element * target = event.GetTargetElement();
    const int index = rowOf(target);
    if (index < 0)
        return;
    const Rml::Element * root = m_rows[size_t(index) % m_rows.size()].root;
    const auto is_in = [&](const char * part) {
        const Rml::Element * element = target;
        while (element != root && !element->IsClassSet(part))
            element = element->GetParentNode();
        return element != root;
    };
    focus();
    const bool is_double = event == Rml::EventId::Dblclick;
    if (is_in("arrow") && root->IsClassSet("can-open"))
        m_events.toggle(index);
    else if (is_in("star"))
        m_events.toggle_favourite(index);
    else if (is_double)
        m_events.toggle(index);
    else
        m_events.show(index);
}
}
