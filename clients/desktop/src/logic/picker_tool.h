#pragma once

#include <functional>
#include <utility>
#include "logic/photo_tool.h"

namespace desktop
{
/// Picks a point of the photo for the white balance.
class PickerTool final : public PhotoTool
{
public:
    explicit PickerTool(std::function<void(model::Point)> pick) : m_pick(std::move(pick)) {}

    bool takesClicks() const override { return true; }
    void click(model::Point point) override { m_pick(point); }
private:
    std::function<void(model::Point)> m_pick;
};
}
