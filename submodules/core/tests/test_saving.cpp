#include <core/photo_changes.h>
#include "workspace_support.h"

namespace
{
class Saving : public WorkspaceTest
{
protected:
    void changeExposureOnDisk(const model::PhotoId & photo, const std::string & from, const std::string & to)
    {
        std::string & text = files->files.at(editOf(photo));
        const size_t at = text.rfind("\"exposure\":" + from);
        ASSERT_NE(at, std::string::npos) << text;
        text.replace(at + 11, from.size(), to);
    }
};
}

TEST_F(Saving, NoFileForAPhotoThatIsOnlyViewed)
{
    auto session = std::make_shared<core::EditSession>(
        (loaded(A), workspace->begin(A, param::exposure, Actor::User).value()));
    ASSERT_TRUE(session->set(param::exposure, 0.5f));
    session->cancel();
    setExposure(A, 0.0f);
    core::undo(*workspace, A, nullptr);
    workspace->setProfileStore(store({}));
    waitForSave();
    workspace->close();
    settle();
    EXPECT_TRUE(workspace->isClosed());
    EXPECT_EQ(files->writes, 0);
    EXPECT_FALSE(files->files.contains(editOf(A)));
}

TEST_F(Saving, HappensAtMostOneSecondAfterTheFirstCommit)
{
    EXPECT_FALSE(workspace->nextDeadline());
    setExposure(A, 1.0f);
    settle();
    const core::Time first = now;
    ASSERT_TRUE(workspace->nextDeadline());
    const core::Time deadline = *workspace->nextDeadline();
    EXPECT_GT(deadline, first);
    EXPECT_LE(deadline, first + 1s);
    EXPECT_EQ(files->writes, 0);

    now += 100ms;
    setExposure(A, 2.0f);
    settle();
    EXPECT_EQ(workspace->nextDeadline(), deadline);
    now = deadline;
    settle();
    EXPECT_EQ(files->writes, 1);
    EXPECT_FALSE(workspace->nextDeadline());
    EXPECT_TRUE(workspace->unsavedPhotos().empty());
}

TEST_F(Saving, CommitDuringASaveIsSavedToo)
{
    setExposure(A, 1.0f);
    settle();
    now += 1s;
    workspace->runPending();
    ASSERT_EQ(workers->waiting.size(), 1u);
    setExposure(A, 2.0f);
    now += 1s;
    workspace->runPending();
    EXPECT_EQ(workers->waiting.size(), 1u) << "one save at a time";
    waitForSave();
    EXPECT_EQ(files->writes, 2);
    start();
    EXPECT_EQ(loaded(A).state()->tone.exposure, 2.0f);
}

namespace
{
class WorkersAtOnce : public core::Workers
{
public:
    void run(core::WorkKind, std::function<void()> work) override
    {
        work();
    }
};
}

TEST_F(Saving, NowWaitsUntilTheFilesAreWritten)
{
    core::Services direct = services();
    direct.workers = std::make_shared<WorkersAtOnce>();
    workspace = std::make_unique<core::Workspace>(std::move(direct));
    workspace->saveNow();
    EXPECT_EQ(files->writes, 0);

    core::load(*workspace, A, nullptr);
    workspace->runPending();
    setExposure(A, 1.0f);
    workspace->saveNow();
    EXPECT_EQ(files->writes, 1);
    EXPECT_TRUE(workspace->unsavedPhotos().empty());
    EXPECT_FALSE(workspace->nextDeadline());
    EXPECT_FALSE(workspace->isClosed());

    setExposure(A, 2.0f);
    waitForSave();
    EXPECT_EQ(files->writes, 2) << "it goes on as before";
}

TEST_F(Saving, HistoryIsRestoredAfterLoading)
{
    const color::ToneCurve curve{{{0.0f, 0.1f}, {1.0f, 0.9f}}};
    core::apply(*workspace, A, {{{param::tone_curve, curve}, {param::exposure, 0.7f}}}, Operation::SetSeveral, Actor::Ai, nullptr);
    setExposure(A, 2.0f);
    core::undo(*workspace, A, nullptr);
    waitForSave();
    const auto before = workspace->find(A)->history().entries();
    start();
    const core::Document & photo = loaded(A);
    EXPECT_TRUE(workspace->unsavedPhotos().empty());
    EXPECT_EQ(photo.history().position(), 1u);
    ASSERT_EQ(photo.history().entries().size(), 3u);
    for (size_t i = 0; i < before.size(); ++i)
    {
        EXPECT_EQ(*photo.history().entries()[i].state, *before[i].state);
        EXPECT_EQ(photo.history().entries()[i].label, before[i].label);
        EXPECT_EQ(photo.history().entries()[i].actor, before[i].actor);
    }
    core::redo(*workspace, A, nullptr);
    settle();
    EXPECT_EQ(workspace->find(A)->state()->tone.exposure, 2.0f);
    workspace->setProfileStore(store({}));
    EXPECT_EQ(workspace->find(A)->history().entries()[0].state->profile, STANDARD.id);
}

TEST_F(Saving, UnknownFieldsStayWithTheStateAndItsFollowers)
{
    files->files[editOf(A)] = R"({"format_version": 1, "position": 1, "stars": 5, "history": [
        {"label": "Original", "actor": "program", "state": {"profile": "Standard look@1"}},
        {"label": "Crop", "actor": "user", "time": 7, "state": {"profile": "Standard look@1", "masks": [0.1, 0.2]}}]})";
    setExposure(A, 1.0f);
    waitForSave();
    const std::string & text = files->files[editOf(A)];
    EXPECT_NE(text.find("\"stars\": 5"), std::string::npos);
    EXPECT_NE(text.find("\"time\":7"), std::string::npos);
    EXPECT_NE(text.find("\"masks\":[0.1,0.2]", text.find("\"exposure\":1.0")), std::string::npos) << text;
    EXPECT_EQ(text.find("\"time\":7"), text.rfind("\"time\":7"));
}

TEST_F(Saving, ExternalChangeWithoutUnsavedChangesReplacesTheEdit)
{
    start({.max_documents = 1});
    setExposure(A, 1.0f);
    waitForSave();
    loaded(B);
    ASSERT_EQ(workspace->find(A), nullptr);
    changeExposureOnDisk(A, "1.0", "3.0");
    const core::Document & photo = loaded(A);
    EXPECT_EQ(exposures(photo), (std::vector<float>{0.0f, 3.0f}));
    EXPECT_EQ(photo.history().current().label, "Exposure");
    EXPECT_EQ(count(EventType::ExternalChange), 0);
}

TEST_F(Saving, ExternalChangeWithUnsavedChangesBecomesANewEntry)
{
    setExposure(A, 1.0f);
    waitForSave();
    changeExposureOnDisk(A, "1.0", "3.0");
    setExposure(A, 2.0f);
    waitForSave();
    const core::Document & photo = *workspace->find(A);
    EXPECT_EQ(exposures(photo), (std::vector<float>{0.0f, 1.0f, 2.0f, 3.0f}));
    EXPECT_EQ(photo.history().current().label, "External change");
    EXPECT_EQ(count(EventType::ExternalChange), 1);
    EXPECT_TRUE(workspace->unsavedPhotos().empty());

    core::undo(*workspace, A, nullptr);
    waitForSave();
    EXPECT_EQ(count(EventType::ExternalChange), 1);
    start();
    EXPECT_EQ(loaded(A).state()->tone.exposure, 2.0f);
    EXPECT_EQ(workspace->find(A)->history().entries().size(), 4u);
}

TEST_F(Saving, FileThatAppearsLaterIsAnExternalChange)
{
    setExposure(A, 1.0f);
    waitForSave();
    const std::string text = files->files[editOf(A)];
    setExposure(B, 2.0f);
    settle();
    files->files[editOf(B)] = text;
    waitForSave();
    EXPECT_EQ(exposures(*workspace->find(B)), (std::vector<float>{0.0f, 2.0f, 1.0f}));
}

TEST_F(Saving, DeletedFileIsWrittenAgain)
{
    setExposure(A, 1.0f);
    waitForSave();
    files->files.erase(editOf(A));
    setExposure(A, 2.0f);
    waitForSave();
    EXPECT_TRUE(files->files.contains(editOf(A)));
    EXPECT_EQ(count(EventType::ExternalChange), 0);
}

TEST_F(Saving, UnreadableFileIsReportedAndThePhotoLoadsWithoutEdits)
{
    files->files[editOf(A)] = "broken";
    Outcome outcome;
    setExposure(A, 1.0f, outcome.done());
    waitForSave();
    EXPECT_TRUE(outcome.succeeded());
    EXPECT_EQ(count(EventType::EditUnreadable), 1);
    EXPECT_EQ(files->files.at(editOf(A) += ".corrupt"), "broken");
    EXPECT_NE(files->files.at(editOf(A)).find("\"exposure\":1.0"), std::string::npos);
}

TEST_F(Saving, EditOfANewerVersionCannotBeChanged)
{
    setExposure(A, 1.0f);
    waitForSave();
    std::string & text = files->files[editOf(A)];
    text.replace(text.find("\"format_version\": 1"), 19, "\"format_version\": 3");
    const std::string before = text;
    start();
    const uint64_t revision = loaded(A).revision();
    EXPECT_EQ(workspace->find(A)->state()->tone.exposure, 1.0f);
    EXPECT_EQ(count(EventType::EditReadOnly), 1);
    EXPECT_EQ(workspace->begin(A, param::exposure, Actor::User).error().code, ErrorCode::ReadOnly);

    Outcome outcomes[6], view, copy_from;
    setExposure(A, 2.0f, outcomes[0].done());
    core::undo(*workspace, A, outcomes[1].done());
    core::redo(*workspace, A, outcomes[2].done());
    core::goTo(*workspace, A, 0, outcomes[3].done());
    core::copySettings(*workspace, B, A, {param::exposure}, Actor::User, outcomes[4].done());
    core::setWhiteBalanceFromPoint(*workspace, A, revision, {0.5f, 0.5f}, 0.1f, Actor::User, outcomes[5].done());
    core::load(*workspace, A, view.done());
    core::copySettings(*workspace, A, B, {param::exposure}, Actor::User, copy_from.done());
    waitForSave();
    for (const Outcome & outcome : outcomes)
        EXPECT_EQ(outcome.error(), ErrorCode::ReadOnly);
    EXPECT_TRUE(view.succeeded());
    EXPECT_TRUE(copy_from.succeeded());
    EXPECT_EQ(files->files[editOf(A)], before);
}

TEST_F(Saving, FailureIsReportedOnceAndRetriedWithoutLosingEdits)
{
    files->disk_full = true;
    setExposure(A, 1.0f);
    waitForSave();
    EXPECT_EQ(count(EventType::SaveFailed), 1);
    EXPECT_EQ(files->writes, 1);
    core::Time previous = now;
    for (int i = 0; i < 3; ++i)
    {
        ASSERT_TRUE(workspace->nextDeadline());
        EXPECT_GT(*workspace->nextDeadline(), previous);
        previous = now = *workspace->nextDeadline();
        settle();
    }
    EXPECT_EQ(files->writes, 4);
    EXPECT_EQ(count(EventType::SaveFailed), 1);
    EXPECT_EQ(workspace->unsavedPhotos(), std::vector{A});

    setExposure(A, 2.0f);
    settle();
    EXPECT_LE(*workspace->nextDeadline(), now + 1s);
    files->disk_full = false;
    waitForSave();
    EXPECT_EQ(count(EventType::SaveRecovered), 1);
    EXPECT_TRUE(workspace->unsavedPhotos().empty());
    start();
    EXPECT_EQ(exposures(loaded(A)), (std::vector<float>{0.0f, 1.0f, 2.0f}));
}

TEST_F(Saving, CloseReportsAFailureAndCanBeRepeated)
{
    setExposure(A, 1.0f);
    settle();
    files->disk_full = true;
    workspace->close();
    settle();
    EXPECT_TRUE(workspace->isClosed());
    EXPECT_EQ(count(EventType::SaveFailed), 1);
    EXPECT_EQ(workspace->unsavedPhotos(), std::vector{A});
    files->disk_full = false;
    workspace->close();
    EXPECT_FALSE(workspace->isClosed());
    settle();
    EXPECT_TRUE(workspace->isClosed());
    EXPECT_TRUE(workspace->unsavedPhotos().empty());
}

TEST_F(Saving, CloseDoesNotWaitForAStarThatWasTakenBack)
{
    enum class Before { TheSave, TheRetry, TheEndOfTheSave };
    for (const Before moment : {Before::TheSave, Before::TheRetry, Before::TheEndOfTheSave})
    {
        SCOPED_TRACE(int(moment));
        start();
        ASSERT_TRUE(core::startMarking(*workspace, {A}, {.rating = 3}));
        settle();
        files->disk_full = moment == Before::TheRetry;
        if (moment == Before::TheRetry)
            waitForSave();
        if (moment == Before::TheEndOfTheSave)
        {
            now += 1s;
            workspace->runPending();
        }
        ASSERT_TRUE(core::startMarking(*workspace, {A}, {.rating = 0}));
        workspace->runPending();
        workspace->close();
        settle();
        EXPECT_TRUE(workspace->isClosed()) << "waitUntilClosed() would never return";
        files->disk_full = false;
        start();
        EXPECT_EQ(loaded(A).mark().rating, 0);
    }
}

TEST_F(Saving, CrashWhileSavingIsRetriedAndLeavesTheOldFile)
{
    setExposure(A, 1.0f);
    waitForSave();
    files->crash_before_replace = true;
    setExposure(A, 2.0f);
    waitForSave();
    EXPECT_EQ(count(EventType::SaveFailed), 1);
    files->crash_before_replace = false;
    start();
    EXPECT_EQ(loaded(A).state()->tone.exposure, 1.0f);
}

TEST_F(Saving, MissingProfileOfASavedEditIsReportedAndItsNameIsKept)
{
    files->files[editOf(A)] = R"({"format_version": 1, "position": 1, "history": [
        {"label": "Original", "actor": "program", "state": {"profile": "Standard look@1"}},
        {"label": "Profile", "actor": "user", "state": {"profile": "Gone@4"}}]})";
    loaded(A);
    settle();
    EXPECT_EQ(count(EventType::ProfileMissing), 1);
    setExposure(A, 1.0f);
    waitForSave();
    EXPECT_EQ(count(EventType::ProfileMissing), 1);
    const std::string & text = files->files[editOf(A)];
    EXPECT_NE(text.find("Gone@4", text.find("Exposure")), std::string::npos) << text;
}

TEST_F(Saving, RenamedPhotoKeepsItsHistory)
{
    setExposure(A, 1.0f);
    waitForSave();
    const model::PhotoId renamed{testPath("D:/photos/renamed.CR2")};
    source->photos[renamed] = photoInfo();
    files->files[renamed.path] = files->files[A.path];
    files->files.erase(A.path);
    start();
    EXPECT_EQ(exposures(loaded(renamed)), (std::vector<float>{0.0f, 1.0f}));
}
