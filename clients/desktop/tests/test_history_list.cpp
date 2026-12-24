#include <gtest/gtest.h>
#include <logic/history_list.h>
#include "test_support.h"
#include "text_support.h"

using namespace desktop;
using core::Operation;

namespace
{
const Texts HUNGARIAN = textsIn("hu");

std::vector<std::string> labels(const Texts & texts, const core::Document & photo)
{
    std::vector<std::string> result;
    for (const MenuItem & item : historyItems(texts, photo, [](size_t) {}))
        result.push_back(item.label);
    return result;
}

void apply(core::Document & photo, model::EditPatch patch, core::Action action, std::optional<std::string> label = {})
{
    ASSERT_TRUE(photo.applyMeasured(patch, action, core::Actor::User, core::GroupId::None, std::move(label)));
}
}

TEST(HistoryList, SaysWhatEachStepChanged)
{
    const auto photo = document();
    apply(*photo, {{{param::exposure, 0.3f}}}, param::exposure);
    apply(*photo, {{{param::contrast, 12.0f}, {param::shadows, -5.0f}}}, Operation::SetSeveral);
    apply(*photo, {{{param::contrast, 1.0f}, {param::shadows, 2.0f}, {param::whites, 3.0f}, {param::vibrance, 4.0f}}}, Operation::SetSeveral);
    apply(*photo, {{{param::noise_reduction, std::string("off")}}}, param::noise_reduction);
    apply(*photo, {{{param::turn, std::string("90")}}}, param::turn);
    apply(*photo, {{{param::temperature, 5200.0f}, {param::tint, 4.0f}}}, Operation::WhiteBalancePoint);
    apply(*photo, {{{param::white_balance_mode, std::string("as_shot")}}}, Operation::ResetSettings);
    apply(*photo, {{{param::crop, color::Crop{0.1f, 0.1f, 0.5f, 0.5f}}, {param::angle, 1.5f}}}, Operation::SetCrop);
    apply(*photo, {{{param::exposure, 1.0f}}}, Operation::ApplyPreset, core::presetLabel("Velvia"));
    apply(*photo, {{{param::exposure, 2.0f}}}, Operation::CopySettings);
    EXPECT_EQ(labels(HUNGARIAN, *photo), (std::vector<std::string>{"Beállítások beillesztve", "Stílus: Velvia",
        "Vágás, Kiegyenesítés +1,50°", "Alaphelyzet: Fehéregyensúly", "Fehéregyensúly 5200 K, +4", "Forgatás 90°",
        "Zajcsökkentés: Ki", "Kontraszt +1, Árnyékok +2 és még 2", "Kontraszt +12, Árnyékok -5", "Expozíció +0,30 EV", "Eredeti"}));
    EXPECT_EQ(stepText(ENGLISH, *photo, 1), "Exposure +0.30 EV");
}

TEST(HistoryList, MarksTheCurrentStepAndThoseUndone)
{
    const auto photo = document();
    ASSERT_TRUE(photo->apply({{{param::exposure, 1.0f}}}, param::exposure, core::Actor::User));
    ASSERT_TRUE(photo->apply({{{param::exposure, 2.0f}}}, param::exposure, core::Actor::Ai));
    photo->undo();
    const std::vector<MenuItem> items = historyItems(ENGLISH, *photo, [&](size_t position) { ASSERT_TRUE(photo->goTo(position)); });
    ASSERT_EQ(items.size(), 3u);
    EXPECT_TRUE(items[0].is_undone && items[0].keys == "AI");
    EXPECT_TRUE(items[1].is_chosen && !items[1].is_undone && items[1].keys.empty());
    items[0].action();
    EXPECT_EQ(photo->history().position(), 2u);
}
