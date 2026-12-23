#include <format>
#include <fstream>
#include <gtest/gtest.h>
#include <core/param_list.h>
#include <logic/editor.h>
#include "workspace_support.h"

using namespace desktop;

namespace
{
constexpr float HALF_THUMB = 0.02f;

class EditorTest : public WorkspaceTest
{
protected:
    EditorTest()
    {
        folder = fs::temp_directory_path() / std::format("pixellight_editor_{}",
            std::chrono::steady_clock::now().time_since_epoch().count());
        fs::create_directories(folder);
        first = makePhoto("first.CR2");
        second = makePhoto("second.CR2");
        editor = std::make_unique<Editor>(*workspace, workers, [this] { ++changes; });
    }
    ~EditorTest() override
    {
        editor.reset();
        fs::remove_all(folder);
    }

    model::PhotoId makePhoto(const char * name)
    {
        std::ofstream(folder / name) << "pixels";
        const model::PhotoId photo{fs::canonical(folder / name)};
        addPhoto(photo);
        return photo;
    }
    void openFirst()
    {
        editor->open(folder / "first.CR2");
        settle();
        ASSERT_NE(editor->document(), nullptr);
    }
    float exposure() const
    {
        return editor->shownState()->tone.exposure;
    }
    size_t entries() const
    {
        return editor->document()->history().entries().size();
    }
    void drag(std::initializer_list<float> positions)
    {
        editor->pressSlider(param::exposure, 0.5f, HALF_THUMB);
        for (const float position : positions)
            editor->moveSlider(position);
    }

    fs::path folder;
    model::PhotoId first, second;
    int changes = 0;
    std::unique_ptr<Editor> editor;
};
}

TEST_F(EditorTest, StartsWithoutAPhoto)
{
    EXPECT_EQ(editor->document(), nullptr);
    EXPECT_EQ(editor->shownState(), nullptr);
    EXPECT_EQ(editor->saveState(), SaveState::NoEdits);
    editor->pressSlider(param::exposure, 0.7f, HALF_THUMB);
    editor->moveSlider(0.8f);
    editor->releaseSlider();
    editor->stepByKey(param::exposure, 1);
    editor->set(param::exposure, 1.0f);
    editor->resetAll();
    editor->undo();
    settle();
    EXPECT_EQ(editor->notice(), "");
}

TEST_F(EditorTest, OpensAPhotoUnderItsRealPath)
{
    editor->open(folder / "." / "FIRST.cr2");
    EXPECT_EQ(editor->opening(), "FIRST.cr2");
    settle();
#ifdef _WIN32
    ASSERT_NE(editor->document(), nullptr);
    EXPECT_EQ(editor->document()->photo(), first);
#endif
    EXPECT_EQ(editor->opening(), "");
}

TEST_F(EditorTest, KeepsThePhotoWhenTheNextOneCannotBeOpened)
{
    openFirst();
    const uint64_t number = editor->photoNumber();
    editor->open(folder / "missing.CR2");
    settle();
    EXPECT_EQ(editor->document()->photo(), first);
    EXPECT_EQ(editor->photoNumber(), number);
    EXPECT_EQ(editor->notice(), "missing.CR2 could not be opened. The file does not exist.");
    editor->dismissNotice();
    EXPECT_EQ(editor->notice(), "");
}

TEST_F(EditorTest, TheLastOpenedPhotoWinsWhateverLoadsFirst)
{
    editor->open(folder / "first.CR2");
    editor->open(folder / "second.CR2");
    ASSERT_EQ(workers->waiting.size(), 2u);
    workers->runOne(1);
    workers->runOne(0);
    settle();
    EXPECT_EQ(editor->document()->photo(), second);

    editor->open(folder / "first.CR2");
    workers->runOne();
    workspace->runPending();
    editor->open(folder / "second.CR2");
    settle();
    EXPECT_EQ(editor->document()->photo(), second);
    EXPECT_EQ(editor->opening(), "");
}

TEST_F(EditorTest, ADragIsOneEntryWithTheNameOfTheSetting)
{
    openFirst();
    drag({0.51f, 0.52f, 0.55f});
    EXPECT_FLOAT_EQ(exposure(), 1.0f);
    EXPECT_EQ(editor->document()->state()->tone.exposure, 0.0f);
    EXPECT_EQ(entries(), 1u);
    editor->releaseSlider();
    EXPECT_FLOAT_EQ(exposure(), 1.0f);
    settle();
    EXPECT_FLOAT_EQ(editor->document()->state()->tone.exposure, 1.0f);
    EXPECT_EQ(entries(), 2u);
    EXPECT_EQ(editor->undoLabel(), core::findParam(param::exposure)->label);
    EXPECT_EQ(editor->document()->history().current().actor, Actor::User);
    EXPECT_EQ(editor->document()->openSessions(), 0u);
}

TEST_F(EditorTest, PressingTheThumbChangesNothing)
{
    openFirst();
    editor->pressSlider(param::exposure, 0.51f, HALF_THUMB);
    EXPECT_EQ(exposure(), 0.0f);
    editor->moveSlider(0.56f);
    EXPECT_FLOAT_EQ(exposure(), 1.0f);
    editor->moveSlider(0.51f);
    editor->releaseSlider();
    settle();
    EXPECT_EQ(entries(), 1u);
}

TEST_F(EditorTest, PressingTheRailMovesTheThumbThere)
{
    openFirst();
    editor->pressSlider(param::exposure, 0.75f, HALF_THUMB);
    EXPECT_FLOAT_EQ(exposure(), 5.0f);
}

TEST_F(EditorTest, CancelBringsTheOldValueBackAndIgnoresTheRestOfTheDrag)
{
    openFirst();
    drag({0.6f});
    editor->cancelChange();
    EXPECT_EQ(exposure(), 0.0f);
    editor->moveSlider(0.9f);
    editor->releaseSlider();
    settle();
    EXPECT_EQ(exposure(), 0.0f);
    EXPECT_EQ(entries(), 1u);
}

TEST_F(EditorTest, UndoDuringADragOnlyCancelsIt)
{
    openFirst();
    editor->set(param::shadows, 20.0f);
    settle();
    drag({0.6f});
    editor->undo();
    settle();
    EXPECT_EQ(exposure(), 0.0f);
    EXPECT_FLOAT_EQ(editor->shownState()->tone.shadows, 20.0f);
}

TEST_F(EditorTest, KeepsAChangeMadeByAnotherClientDuringADrag)
{
    openFirst();
    drag({0.55f});
    core::apply(*workspace, first, {{{param::shadows, 30.0f}}}, "Shadows", Actor::Ai, nullptr);
    settle();
    EXPECT_FLOAT_EQ(editor->shownState()->tone.shadows, 30.0f);
    editor->releaseSlider();
    settle();
    EXPECT_FLOAT_EQ(editor->document()->state()->tone.shadows, 30.0f);
    EXPECT_FLOAT_EQ(editor->document()->state()->tone.exposure, 1.0f);
}

TEST_F(EditorTest, AHeldArrowKeyIsOneEntry)
{
    openFirst();
    for (int i = 0; i < 5; ++i)
        editor->stepByKey(param::exposure, 1);
    EXPECT_FLOAT_EQ(exposure(), 0.5f);
    editor->finishKeys();
    settle();
    EXPECT_EQ(entries(), 2u);
    editor->stepByKey(param::exposure, 1);
    editor->stepByKey(param::shadows, 1);
    editor->finishKeys();
    settle();
    EXPECT_EQ(entries(), 4u);
}

TEST_F(EditorTest, UndoAndRedoFollowTheNamesOfTheHistory)
{
    openFirst();
    EXPECT_EQ(editor->undoLabel(), "");
    editor->set(param::exposure, 1.0f);
    editor->set(param::shadows, 20.0f);
    settle();
    EXPECT_EQ(editor->undoLabel(), "Shadows");
    EXPECT_EQ(editor->redoLabel(), "");
    editor->undo();
    settle();
    EXPECT_EQ(editor->undoLabel(), "Exposure");
    EXPECT_EQ(editor->redoLabel(), "Shadows");
    editor->redo();
    settle();
    EXPECT_FLOAT_EQ(editor->shownState()->tone.shadows, 20.0f);
}

TEST_F(EditorTest, AWrongValueIsReportedAndChangesNothing)
{
    openFirst();
    editor->set(param::exposure, 99.0f);
    settle();
    EXPECT_EQ(exposure(), 0.0f);
    EXPECT_TRUE(editor->notice().starts_with("This value cannot be used")) << editor->notice();
}

TEST_F(EditorTest, ResetsOneOrAllSettings)
{
    openFirst();
    editor->set(param::exposure, 1.0f);
    editor->set(param::shadows, 20.0f);
    editor->reset(param::exposure);
    settle();
    EXPECT_EQ(exposure(), 0.0f);
    EXPECT_FLOAT_EQ(editor->shownState()->tone.shadows, 20.0f);
    editor->resetAll();
    settle();
    EXPECT_EQ(*editor->shownState(), *editor->document()->history().entries().front().state);
}

TEST_F(EditorTest, ShowsTheStateOfSaving)
{
    openFirst();
    EXPECT_EQ(editor->saveState(), SaveState::NoEdits);
    editor->set(param::exposure, 1.0f);
    settle();
    EXPECT_EQ(editor->saveState(), SaveState::Waiting);
    waitForSave();
    EXPECT_EQ(editor->saveState(), SaveState::Saved);
    EXPECT_TRUE(files->files.contains(editOf(first)));

    files->disk_full = true;
    editor->set(param::exposure, 2.0f);
    waitForSave();
    EXPECT_EQ(editor->saveState(), SaveState::Failed);
    EXPECT_TRUE(editor->notice().contains("could not be saved")) << editor->notice();
    files->disk_full = false;
    now += 1min;
    settle();
    EXPECT_EQ(editor->saveState(), SaveState::Saved);
    EXPECT_EQ(editor->notice(), "");
}

TEST_F(EditorTest, SaysWhenTheSavedEditsCannotBeRead)
{
    files->files[editOf(first)] = "damaged";
    openFirst();
    EXPECT_TRUE(editor->notice().contains("could not be read")) << editor->notice();
}

TEST_F(EditorTest, AnotherPhotoEndsTheDrag)
{
    openFirst();
    drag({0.6f});
    editor->open(folder / "second.CR2");
    settle();
    EXPECT_FALSE(editor->isChanging());
    EXPECT_EQ(exposure(), 0.0f);
    EXPECT_EQ(workspace->find(first)->openSessions(), 0u);
}

TEST_F(EditorTest, NothingHappensAfterItsEnd)
{
    openFirst();
    const auto later = editor->later();
    drag({0.6f});
    editor->releaseSlider();
    editor->open(folder / "second.CR2");
    editor.reset();
    later([this](desktop::Editor & e) { e.open(folder / "second.CR2"); });
    const int before = changes;
    settle();
    EXPECT_EQ(changes, before);
    EXPECT_EQ(workspace->find(first)->openSessions(), 0u);
}
