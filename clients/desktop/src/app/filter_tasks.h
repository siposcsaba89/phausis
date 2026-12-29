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
#include "app/part.h"
#include "app/sharpness_tasks.h"
#include "logic/actions.h"
#include "logic/dialog_content.h"
#include "logic/gallery.h"
#include "logic/texts.h"
#include "logic/window_content.h"

namespace desktop
{
/// The bar above the gallery that chooses which photos are shown, and the list for their order.
class FilterTasks final : public Part
{
public:
    /// The order by sharpness starts the calculation of what is missing.
    FilterTasks(const Shared & shared, SharpnessTasks & sharpness);

    void addActions(Actions & actions) override;
    bool openList(std::string_view name, Rml::Element & button) override;
    /// The same number again shows all.
    void chooseRating(int stars);
    /// "time", "name", "rating" or "sharpness".
    void sortBy(std::string_view name);
    void toggleFlag(core::Flag flag);
    void clear();
    void describe(WindowContent & content) const override;
private:
    std::vector<MenuItem> itemsOf(std::string_view list, Rml::Element & button);
    void sortBy(SortBy by);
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
    SharpnessTasks & m_sharpness;
};
}
