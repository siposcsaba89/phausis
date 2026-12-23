#include "test_support.h"

namespace
{
std::shared_ptr<const model::EditState> state(float exposure)
{
    model::EditState result;
    result.tone.exposure = exposure;
    return std::make_shared<const model::EditState>(result);
}
}

TEST(History, UndoToTheStartAndRedo)
{
    core::History history(state(0.0f));
    EXPECT_FALSE(history.undo());
    EXPECT_FALSE(history.redo());
    EXPECT_TRUE(history.add({state(1.0f), param::exposure}));
    EXPECT_TRUE(history.add({state(2.0f), param::exposure}));

    EXPECT_TRUE(history.undo());
    EXPECT_TRUE(history.undo());
    EXPECT_FALSE(history.undo());
    EXPECT_EQ(history.position(), 0u);
    EXPECT_EQ(history.current().state->tone.exposure, 0.0f);
    EXPECT_TRUE(history.redo());
    EXPECT_TRUE(history.redo());
    EXPECT_FALSE(history.redo());
    EXPECT_EQ(history.current().state->tone.exposure, 2.0f);
}

TEST(History, NewEditAfterUndoRemovesTheUndoneEntries)
{
    core::History history(state(0.0f));
    for (float exposure : {1.0f, 2.0f, 3.0f})
        history.add({state(exposure), param::exposure});
    history.undo();
    history.undo();
    EXPECT_TRUE(history.add({state(5.0f), param::exposure}));
    ASSERT_EQ(history.entries().size(), 3u);
    EXPECT_EQ(history.entries()[1].state->tone.exposure, 1.0f);
    EXPECT_EQ(history.entries()[2].state->tone.exposure, 5.0f);
    EXPECT_FALSE(history.redo());
}

TEST(History, UnchangedStateKeepsTheUndoneEntries)
{
    core::History history(state(0.0f));
    history.add({state(1.0f), param::exposure});
    history.undo();
    EXPECT_FALSE(history.add({state(0.0f), param::exposure}));
    EXPECT_EQ(history.entries().size(), 2u);
    EXPECT_TRUE(history.redo());
}

TEST(History, LimitKeepsTheOriginal)
{
    core::History history(state(-1.0f));
    for (int i = 0; i < 100; ++i)
        history.add({state(float(i)), param::exposure});
    EXPECT_EQ(history.entries().size(), 101u);
    EXPECT_EQ(history.entries()[1].state->tone.exposure, 0.0f);

    history.add({state(100.0f), param::exposure});
    history.add({state(101.0f), param::exposure});
    ASSERT_EQ(history.entries().size(), 101u);
    EXPECT_EQ(history.position(), 100u);
    EXPECT_EQ(history.entries()[0].state->tone.exposure, -1.0f);
    EXPECT_EQ(history.entries()[1].state->tone.exposure, 2.0f);
    EXPECT_EQ(history.current().state->tone.exposure, 101.0f);
}

TEST(History, GoToEntry)
{
    core::History history(state(0.0f));
    history.add({state(1.0f), param::exposure});
    history.add({state(2.0f), param::exposure});
    EXPECT_TRUE(history.goTo(0));
    EXPECT_EQ(history.current().state->tone.exposure, 0.0f);
    EXPECT_TRUE(history.goTo(2));
    EXPECT_EQ(history.current().state->tone.exposure, 2.0f);
    EXPECT_EQ(history.goTo(3).error().code, ErrorCode::InvalidValue);
    EXPECT_EQ(history.position(), 2u);
}

TEST(History, TheFirstEditFreezesTheOriginal)
{
    core::History history(state(0.0f));
    EXPECT_TRUE(history.replaceOriginal(state(0.1f)));
    EXPECT_EQ(history.current().state->tone.exposure, 0.1f);
    history.add({state(1.0f), param::exposure});
    EXPECT_FALSE(history.replaceOriginal(state(0.2f)));
    history.undo();
    EXPECT_FALSE(history.replaceOriginal(state(0.2f)));
    EXPECT_EQ(history.current().state->tone.exposure, 0.1f);
}

TEST(History, GroupIdsAreRandom)
{
    const core::GroupId a = core::randomGroupId(), b = core::randomGroupId();
    EXPECT_NE(a, core::GroupId::None);
    EXPECT_NE(a, b);
}
