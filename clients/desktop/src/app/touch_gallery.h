#pragma once

#include <functional>
#include <string>
#include <vector>
#include <app/file_tasks.h>
#include <app/gallery_view.h>
#include <app/group_tasks.h>
#include <app/large_view.h>
#include <app/part.h>
#include <app/preset_tasks.h>
#include <app/settings_tasks.h>

namespace desktop
{
/// What fingers do in the gallery of a layout for them: a tap opens a photo, or adds it to the chosen ones after choosing has begun. The chosen
/// photos are the selection of the gallery, which can be empty here.
class TouchGallery final : public Part
{
public:
    struct Others
    {
        LargeView & large;
        GroupTasks & groups;
        FileTasks & files;
        SettingsTasks & settings;
        PresetTasks & presets;
    };

    TouchGallery(const Shared & shared, Others others) : m_shared(shared), m_others(others) {}

    void addActions(Actions & actions) override;
    void describe(WindowContent & content) const override;
    bool openList(std::string_view name, Rml::Element & button) override;
    void update() override;

    bool isChoosing() const { return m_is_choosing; }
    void tap(int photo);
    /// Begins to choose, or adds all photos from the one that was chosen last.
    void hold(int photo);
    void tapDay(const PhotoDay & day);
    void tapGroup(int photo, GroupClick click);
    void startSearch() { m_is_searching = true; }
    /// False when it is not open. A layout with a field that is always visible has nothing to close.
    bool closeSearch();
    /// Closes what is open in the gallery. False when there is nothing.
    bool goBack();
private:
    void startChoosing();
    void stopChoosing();
    std::vector<MenuItem> menuOf(std::string_view name, Rml::Element & button);

    const Shared & m_shared;
    Others m_others;
    bool m_is_choosing = false;
    bool m_is_searching = false;
    uint64_t m_list = 0;
};
}
