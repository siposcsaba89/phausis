#pragma once

#include <string>
#include <vector>
#include "app/part.h"
#include "logic/curve_tool.h"
#include "logic/overview_map.h"
#include "logic/photo_counts.h"
#include "logic/section_order.h"

namespace desktop
{
/// The order of the sections of the editor and which ones are folded, and everything else that is remembered of the editor.
class PanelTasks final : public Part
{
public:
    /// Gives the others their settings.
    PanelTasks(const Shared & shared, CurveTool & curve, PhotoCounts & counts, OverviewMap & map);

    std::vector<DialogField> settings(const Texts & texts) override;
    const std::vector<std::string> & folded() const { return m_folded; }
    const SectionOrder & order() const { return m_order; }
    void toggleSection(const std::string & id);
    /// Instead of all sections, for a layout that shows only one. The open one closes.
    void openGroup(const std::string & id);
    /// False when none was open.
    bool closeGroup();
    void describe(WindowContent & content) const override;
    /// Empty when it is not the title of a section that can be moved.
    std::vector<MenuItem> menuOf(Rml::Element * element);
    /// At the end of the program.
    void save();
private:
    const Shared & m_shared;
    const CurveTool & m_curve;
    const PhotoCounts & m_counts;
    const OverviewMap & m_map;
    std::vector<std::string> m_folded{"curve", "lens"}; /// also names that only another version knows
    SectionOrder m_order; /// as it was saved, empty for the standard one
    common::EditorSettings m_saved;
    std::string m_group; /// or empty

    common::EditorSettings toSave() const;
};
}
