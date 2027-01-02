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
#include "app/dialog_tiles.h"
#include "app/element_pointer.h"
#include "app/photo_element.h"
#include "gpu/graphics.h"
#include "logic/dialog_content.h"
#include "logic/texts.h"

namespace desktop
{
/// One dialog and one menu over the window, and the menu can be over the dialog. While something is open, everything below
/// gets no input. It is a document of its own, so RmlUi keeps the keyboard inside.
class Dialogs
{
public:
    /// Null when the file is missing.
    static std::unique_ptr<Dialogs> create(Rml::Context & context, gpu::Graphics & graphics, const Texts & texts);
    ~Dialogs();
    Dialogs(const Dialogs &) = delete;
    Dialogs & operator=(const Dialogs &) = delete;

    /// Replaces the dialog that is open. The function is called before each frame. With an input there is a text field.
    void show(DescribeDialog describe, std::optional<std::string> input = {});
    /// Shown in the dialog as its problem, because a notice would lie below it. Stays until the user opens a list or a menu.
    void tell(Message problem);
    void useLargeTargets(bool is_for_fingers);
    /// A context menu. It closes before an item runs. The place is in pixels.
    void showMenu(std::vector<MenuItem> items, model::Point place);
    /// Context menus have higher items for a finger from now on.
    void setForFingers(bool is_for_fingers);
    /// The drop-down list of a control of any document. The control has the class "open" meanwhile.
    void showList(Rml::Element & control, std::vector<MenuItem> items);
    /// Stays open when an item is chosen. The function is called before each frame.
    void showLiveList(Rml::Element & control, std::function<std::vector<MenuItem>()> describe);
    /// For a tile of the open dialog. Empty when it has no picture. Those that are not seen any more are dropped.
    void addPicture(size_t picture, std::optional<Thumbnail> thumbnail);
    /// The numbers get another meaning.
    void dropPictures();
    /// Those that are seen and have not come.
    size_t missingPictures() const;
    /// The dialog and the menu.
    void close();
    void closeMenu();
    /// A dialog or a menu.
    bool isOpen() const;
    bool isDialog() const;
    /// Also when it is over a dialog.
    bool isMenu() const;
    /// Another one for each dialog, and after each end.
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
    struct Field
    {
        std::string label;
        std::string note;
        std::string value;
        std::string choice;
        std::string text;
        std::string ending;
        int number = 0;
        bool has_list = false;
        bool has_text = false;
        bool has_slider = false;
        bool has_switch = false;
        bool is_on = false;
        bool is_long = false;
        std::string button;

        bool operator==(const Field &) const = default;
    };
    struct Content
    {
        std::string title;
        bool is_wide = false;
        std::vector<std::string> lines;
        std::vector<Field> fields;
        std::string ending;
        std::string problem;
        std::vector<DialogRow> rows;
        bool has_list = false;
        std::string list_title;
        std::string list_height = "0dp";
        std::string space_above = "0dp";
        std::string space_below = "0dp";
        std::vector<DialogRow> list; /// the ones that are seen
        int list_start = 0; /// the first of them
        bool has_notes = false;
        bool has_checks = false;
        bool has_tiles = false;
        std::vector<DialogButton> buttons;
        bool has_progress = false;
        std::string progress = "0%";
        bool has_pictures = false;
        std::string upper_picture; /// its label
        std::string lower_picture;
        bool has_input = false;
        std::vector<DialogTab> tabs;

        bool operator==(const Content &) const = default;
    };

    Dialogs(Rml::Context & context, const Texts & texts);
    bool start(gpu::Graphics & graphics);
    PhotoElement * attachPicture(const std::string & id, const gpu::UiTexture & texture);
    static void showPicture(PhotoElement & element, model::Size size);
    void openMenu(std::vector<MenuItem> items);
    void show();
    static std::vector<Field> describe(const std::vector<DialogField> & fields);
    void describe(const DialogList & list, Content & content);
    /// Of a row and its tiles, in pixels.
    float rowHeight() const;
    /// The rows that have room in the window, for a list that is as tall as possible.
    size_t roomForRows(const Content & content) const;
    void scrollList(int pages);
    void scrollToRow(size_t row);
    /// The text field of a setting, or null.
    Rml::Element * textOf(size_t field) const;
    void openField(size_t field, Rml::Element & button);
    void focusFirst();
    void focusItem(Rml::Element & item);
    void refreshItems();
    void measureMenu();
    void placeMenu();
    void press(size_t button);
    void openTab(size_t tab);
    void choose(size_t item);
    void toggle(size_t field);
    void pressField(size_t field);
    void toggleRow(size_t seen_row, bool with_shift = false);
    /// Opens it, or its check.
    void pressRow(size_t seen_row);
    void moveInMenu(int step);
    Rml::ElementList buttons() const;

    Rml::Context & m_context;
    const Texts & m_texts;
    Rml::ElementDocument * m_document = nullptr;
    Rml::DataModelHandle m_model;
    Content m_content;
    std::vector<MenuItem> m_items;
    std::function<std::vector<MenuItem>()> m_describe_items; /// of a list that stays open
    DescribeDialog m_describe;
    Message m_told;
    std::vector<DialogField> m_fields; /// as described last
    std::function<void(size_t)> m_toggle_row;
    std::function<void(size_t)> m_toggle_to_row;
    std::function<void(size_t)> m_open_row;
    std::function<void(int)> m_move_row;
    std::optional<size_t> m_current_row;
    std::function<bool(const KeyPress &)> m_catch_key;
    std::unique_ptr<DialogTiles> m_tiles;
    PhotoElement * m_upper_picture = nullptr;
    PhotoElement * m_lower_picture = nullptr;
    std::vector<DialogTiles::Block> m_blocks; /// of the rows that are open and seen
    std::function<void()> m_cancel;
    std::optional<std::string> m_input;
    model::Point m_place; /// of the context menu
    ElementPointer m_control; /// of the list
    model::Point m_list_size;
    bool m_is_dialog = false;
    bool m_is_menu = false;
    bool m_is_list = false; /// the menu
    bool m_opened_by_key = false;
    bool m_dialog_is_new = false;
    bool m_menu_is_new = false;
    uint64_t m_number = 0;
};
}
