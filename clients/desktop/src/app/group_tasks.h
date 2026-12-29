#pragma once

#include <string>
#include <vector>
#include <app/part.h>
#include <app/sharpness_tasks.h>

namespace desktop
{
/// The groups of the gallery: the switch, opening and closing, and what the window tells about them.
class GroupTasks final : public Part
{
public:
    GroupTasks(const Shared & shared, SharpnessTasks & sharpness) : m_shared(shared), m_sharpness(sharpness) {}

    void addActions(Actions & actions) override;
    void describe(WindowContent & content) const override;
    std::vector<DialogField> settings(const Texts & texts) override;
    /// For the menu of the current photo. Empty when it is in no group.
    std::vector<MenuItem> menuItems() const;
    /// The number of a closed group opens it, that of an open one selects its photos.
    void clickNumber(int photo);
    void findSharpest(int photo);
private:
    void toggleAll();
    void toggleCurrent();

    const Shared & m_shared;
    SharpnessTasks & m_sharpness;
};
}
