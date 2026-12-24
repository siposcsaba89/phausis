#pragma once

#include <optional>
#include <string_view>
#include <model/render.h>

namespace desktop
{
/// What the histogram and the clipping numbers count. This belongs to the window and not to the edit.
enum class CountedArea
{
    WholePhoto, /// as it is cropped
    VisiblePart
};

std::string_view nameOf(CountedArea area);
std::optional<CountedArea> findCountedArea(std::string_view name);

/// The counted pixels of the open photo. Those of the whole photo change only with the look of the photo, so zooming and
/// moving never changes them.
class PhotoCounts
{
public:
    CountedArea area() const;
    void setArea(CountedArea area);
    void toggleArea();

    /// Another photo is open.
    void clear();
    /// Of the picture on the screen, which can be a part of the photo.
    void addShown(const model::RenderRequest & picture, const std::optional<model::RenderStatistics> & counts);
    /// Of a small picture of the whole photo. A rough one is only for the time of a change.
    void addSmall(const model::RenderRequest & picture, const model::RenderStatistics & counts, bool is_rough);
    /// The whole photo is wanted and was not counted yet with this look.
    bool needsWhole(const model::RenderRequest & look, bool rough_is_enough) const;
    /// Of the chosen area. For a moment they can be those from before the last change.
    const std::optional<model::RenderStatistics> & current() const;
private:
    enum class Source
    {
        Rough,
        Small,
        Shown
    };

    bool isCounted(const model::RenderRequest & look) const;

    CountedArea m_area = CountedArea::WholePhoto;
    std::optional<model::RenderStatistics> m_visible;
    std::optional<model::RenderStatistics> m_whole;
    std::optional<model::RenderRequest> m_whole_look;
    Source m_whole_source = Source::Shown;
};
}
