#pragma once

#include <string>
#include <app/part.h>

namespace desktop
{
/// The choice between the layouts of the window.
class LayoutTasks final : public Part
{
public:
    struct Choice
    {
        std::string name;
        std::string_view text; /// its key
    };

    /// What can be chosen, and the choice of this run.
    LayoutTasks(const Shared & shared, std::vector<Choice> all, std::string choice);

    std::vector<DialogField> settings(const Texts & texts) override;
    const std::string & choice() const { return m_choice; }
    /// The window was loaded with the choice, or it could not be loaded and shows the layout before.
    void loaded(bool is_usable);
private:
    std::vector<MenuItem> choices();
    void choose(const std::string & name);

    const Shared & m_shared;
    std::vector<Choice> m_all;
    std::string m_choice;
    std::string m_usable; /// the last one that could be loaded
};
}
