#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <vector>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/EventListener.h>
#include "logic/folder_tree.h"
#include "logic/texts.h"

namespace desktop
{
/// The folder panel at the left of the gallery. It has elements only for the visible rows.
class FolderView final : private Rml::EventListener
{
public:
    static constexpr float SMALLEST_WIDTH = 170.0f; /// at 100 %
    static constexpr float LARGEST_WIDTH = 520.0f;
    static constexpr float NORMAL_WIDTH = 240.0f;

    struct Events
    {
        std::function<void(int)> show; /// the index of a row
        std::function<void(int)> toggle;
        std::function<void(int)> toggle_favourite;
        std::function<void(float)> resize; /// at 100 %
    };

    FolderView(Rml::ElementDocument & document, const Texts & texts, Events events);
    ~FolderView() override;

    /// At most a part of the window. Called before the elements are updated.
    void setWidth(float width);
    /// Brings the rows up to date. Called after an update of the elements while the panel is visible. True when they have to
    /// be updated again.
    bool sync(FolderTree & tree);
    int rowsOnPage() const;
    size_t elements() const;
    float scrollPosition() const;
    /// Takes effect with the next sync().
    void scrollTo(float position);

    /// The index of a row, or -1.
    int rowAt(const Rml::Element * element) const;
    /// Null while the row is not visible.
    Rml::Element * elementOf(int row) const;
    bool hasFocus() const;
    void focus();
    void leave();
private:
    struct Row
    {
        Rml::Element * root = nullptr;
        Rml::Element * arrow = nullptr;
        Rml::Element * icon = nullptr;
        Rml::Element * label = nullptr;
        Rml::ElementText * text = nullptr;
        int index = -1;
        uint64_t number = 0;
    };

    void ProcessEvent(Rml::Event & event) override;
    Row createRow();
    void fill(Row & row, const FolderRow & content);
    int rowOf(const Rml::Element * element) const;
    void showTip(const FolderTree & tree);
    float dp() const;

    Rml::ElementDocument & m_document;
    const Texts & m_texts;
    Events m_events;
    Rml::Element * m_panel;
    Rml::Element * m_viewport;
    Rml::Element * m_content;
    Rml::Element * m_edge;
    Rml::Element * m_tip;
    Rml::ElementText * m_tip_text;
    Rml::ElementPtr m_pattern;
    std::vector<Row> m_rows;
    int m_count = -1;
    uint64_t m_number = 0;
    FolderRow m_top_row; /// keeps its place when rows above it come or go
    int m_top_index = 0;
    float m_normal_row = 28.0f; /// at 100 %, like the next two
    float m_step = 14.0f; /// for each folder around
    float m_fixed_width = 0.0f; /// 0: the user chooses it
    float m_row_height = 0.0f;
    float m_width = 0.0f;
    std::optional<float> m_scroll_to;
};
}
