#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <RmlUi/Core/Element.h>
#include <core/photo_filter.h>
#include "app/dialogs.h"
#include "logic/actions.h"
#include "logic/dialog_content.h"
#include "logic/gallery.h"
#include "logic/texts.h"
#include "logic/window_content.h"

namespace desktop
{
/// The bar above the gallery that chooses which photos are shown, and the list for their order. Belongs to the main
/// thread. It must end before all it was given.
class FilterTasks
{
public:
    static constexpr std::string_view EDITED_LIST = "filter_edited";
    static constexpr std::string_view MORE_LIST = "filter_more";
    static constexpr std::string_view SORT_LIST = "sort";

    /// The function gets the order the user has chosen.
    FilterTasks(Gallery & gallery, Dialogs & dialogs, const Texts & texts, std::function<void(SortBy)> choose_order);
    FilterTasks(const FilterTasks &) = delete;
    FilterTasks & operator=(const FilterTasks &) = delete;

    void addActions(Actions & actions);
    /// The items of a list of the bar, or nothing when it has another name.
    std::vector<MenuItem> itemsOf(std::string_view list, Rml::Element & button);
    /// The same number again shows all.
    void chooseRating(int stars);
    void toggleFlag(core::Flag flag);
    void clear();
    void describe(WindowContent & content) const;
private:
    template <typename Change>
    void change(Change change);
    std::vector<MenuItem> moreItems(Rml::Element & button);
    std::vector<MenuItem> kindItems();
    std::vector<MenuItem> nameItems(std::string core::PhotoDetails::* name, std::string core::PhotoFilter::* wanted);
    std::vector<MenuItem> isoItems();
    std::vector<MenuItem> dayItems();
    void askIso();
    void askDays();
    /// The function gets both texts and returns false when one of them is not valid.
    void askRange(std::string title, std::string note, std::string from, std::string to,
        std::function<std::optional<core::PhotoFilter>(const std::string &, const std::string &)> read);
    std::string kindText() const;
    std::string isoText() const;
    std::string dayText() const;

    Gallery & m_gallery;
    Dialogs & m_dialogs;
    const Texts & m_texts;
    std::function<void(SortBy)> m_choose_order;
};
}
