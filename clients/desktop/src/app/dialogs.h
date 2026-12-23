#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/DataModelHandle.h>
#include <RmlUi/Core/ElementDocument.h>
#include <SDL3/SDL_events.h>
#include <model/image.h>
#include "logic/dialog_content.h"
#include "logic/texts.h"

namespace desktop
{
/// One dialog or one context menu over the window. While it is open, everything else gets no input. It is a document of its
/// own, so RmlUi keeps the keyboard inside.
class Dialogs
{
public:
    /// Null when the file is missing.
    static std::unique_ptr<Dialogs> create(Rml::Context & context, const Texts & texts);
    ~Dialogs();
    Dialogs(const Dialogs &) = delete;
    Dialogs & operator=(const Dialogs &) = delete;

    /// Replaces what is open. The function is called before each frame. With an input there is a text field.
    void show(DescribeDialog describe, std::optional<std::string> input = {});
    /// Closes before an item runs. The place is in pixels.
    void showMenu(std::vector<MenuItem> items, model::Point place);
    void close();
    bool isOpen() const;
    bool isMenu() const;
    /// Another one for each dialog and menu, and after each end.
    uint64_t number() const;
    std::string input() const;

    /// False when the key belongs to the elements.
    bool pressKey(const SDL_KeyboardEvent & event);
    /// Brings the elements up to date. Called before the others are updated.
    void update();
    /// After another document was loaded.
    void pullToFront();
    Rml::ElementDocument & document();
private:
    struct Content
    {
        std::string title;
        std::vector<std::string> lines;
        std::string ending;
        std::string problem;
        std::vector<DialogRow> rows;
        std::vector<DialogButton> buttons;
        bool has_progress = false;
        std::string progress = "0%";
        std::vector<MenuItem> items;
        bool is_menu = false;
        bool has_input = false;

        bool operator==(const Content &) const = default;
    };

    Dialogs(Rml::Context & context, const Texts & texts);
    bool start();
    void open();
    void focusFirst();
    void placeMenu();
    void press(size_t button);
    void choose(size_t item);
    void moveInMenu(int step);
    Rml::ElementList buttons() const;

    Rml::Context & m_context;
    const Texts & m_texts;
    Rml::ElementDocument * m_document = nullptr;
    Rml::DataModelHandle m_model;
    Content m_content;
    DescribeDialog m_describe;
    std::function<void()> m_cancel;
    std::optional<std::string> m_input;
    model::Point m_place;
    bool m_is_open = false;
    bool m_is_new = false;
    uint64_t m_number = 0;
};
}
