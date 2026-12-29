#include <format>
#include <fstream>
#include <gtest/gtest.h>
#include <core/param_list.h>
#include <logic/editor.h>
#include <logic/messages.h>
#include <logic/window_content.h>
#include "text_support.h"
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
        folder = fs::canonical(fs::temp_directory_path()) / std::format("phausis_editor_{}",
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
    std::string notice() const
    {
        const Message message = editor->notice();
        return message ? message(ENGLISH) : std::string();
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
    const int before = changes;
    editor->moveSlider(0.55f);
    EXPECT_EQ(changes, before) << "the same value needs no new frame";
    EXPECT_EQ(editor->document()->state()->tone.exposure, 0.0f);
    EXPECT_EQ(entries(), 1u);
    editor->releaseSlider();
    EXPECT_FLOAT_EQ(exposure(), 1.0f);
    settle();
    EXPECT_FLOAT_EQ(editor->document()->state()->tone.exposure, 1.0f);
    EXPECT_EQ(entries(), 2u);
    EXPECT_EQ(stepLabel(ENGLISH, editor->undoStep()), core::findParam(param::exposure)->label);
    EXPECT_EQ(editor->document()->history().current().actor, Actor::User);
    EXPECT_EQ(editor->document()->openSessions(), 0u);
}

TEST(WindowContentTest, AChangedProfileIsMarkedAlsoWithoutAnOpenGroup)
{
    WindowContent content;
    content.sections = {{.id = std::string(PROFILE_SECTION), .controls = {Control()}, .changed = true},
        {.id = std::string(CURVE_SECTION), .controls = {Control()}}, {.id = std::string(COLOUR_SECTION), .controls = {Control()}}};
    splitSections(content);
    EXPECT_TRUE(content.profile_changed);
    EXPECT_TRUE(content.group.id.empty());
}

TEST_F(EditorTest, AKnobHeldByAnywhereGoesAsFarAsTheFinger)
{
    openFirst();
    editor->pressSlider(param::exposure, 0.2f, 2.0f);
    EXPECT_EQ(exposure(), 0.0f);
    editor->moveSlider(0.25f);
    EXPECT_FLOAT_EQ(exposure(), 1.0f);
    editor->releaseSlider();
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

TEST_F(EditorTest, UndoAndRedoFollowTheNamesOfTheHistory)
{
    openFirst();
    EXPECT_EQ(stepLabel(ENGLISH, editor->undoStep()), "");
    editor->set(param::exposure, 1.0f);
    editor->set(param::shadows, 20.0f);
    settle();
    EXPECT_EQ(stepLabel(ENGLISH, editor->undoStep()), "Shadows");
    EXPECT_EQ(stepLabel(ENGLISH, editor->redoStep()), "");
    editor->undo();
    settle();
    EXPECT_EQ(stepLabel(ENGLISH, editor->undoStep()), "Exposure");
    EXPECT_EQ(stepLabel(ENGLISH, editor->redoStep()), "Shadows");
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
    EXPECT_TRUE(notice().starts_with("This value cannot be used")) << notice();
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
    EXPECT_TRUE(notice().contains("could not be saved")) << notice();
    files->disk_full = false;
    now += 1min;
    settle();
    EXPECT_EQ(editor->saveState(), SaveState::Saved);
    EXPECT_EQ(notice(), "");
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
