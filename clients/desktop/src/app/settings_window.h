#pragma once

#include <memory>
#include <string>
#include <vector>
#include "app/key_page.h"
#include "app/part.h"
#include "logic/look_credits.h"

namespace desktop
{
/// The dialog with all settings. What the other parts have for its first page comes from Part::settings().
class SettingsWindow final : public Part
{
public:
    using Parts = std::vector<std::unique_ptr<Part>>;

    SettingsWindow(const Shared & shared, const Parts & parts);

    void addActions(Actions & actions) override;
private:
    enum class Page
    {
        General,
        Keys,
        About
    };

    void open();
    void show(Page page);
    DialogContent describe(const Texts & texts);
    void describeGeneral(const Texts & texts, DialogContent & content) const;
    void describeAbout(const Texts & texts, DialogContent & content);

    const Shared & m_shared;
    const Parts & m_parts;
    KeyPage m_keys;
    Page m_page = Page::General;
    std::vector<LookCredit> m_credits; /// read when they are shown
    size_t m_current_credit = 0;
};
}
