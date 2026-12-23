#include "workspace_support.h"

namespace
{
class Workspace : public WorkspaceTest
{
};
}

TEST_F(Workspace, CommandsForAPhotoThatIsNotLoadedKeepTheirOrder)
{
    std::vector<int> order;
    for (int i = 1; i <= 3; ++i)
        setExposure(A, float(i), [&, i](const auto & result) {
            EXPECT_TRUE(result);
            order.push_back(i);
        });
    workspace->runPending();
    EXPECT_TRUE(order.empty());
    EXPECT_EQ(workspace->find(A), nullptr);
    settle();
    EXPECT_EQ(order, (std::vector<int>{1, 2, 3}));
    EXPECT_EQ(exposures(*workspace->find(A)), (std::vector<float>{0.0f, 1.0f, 2.0f, 3.0f}));
    EXPECT_EQ(source->reads[A], 1);
}

TEST_F(Workspace, CompletionsComeOnlyFromRunPending)
{
    loaded(A);
    Outcome outcome;
    setExposure(A, 1.0f, outcome.done());
    EXPECT_EQ(outcome.calls, 0);
    workspace->runPending();
    EXPECT_TRUE(outcome.succeeded());
}

TEST_F(Workspace, FailedLoadCompletesAllWaitingCommandsAndTheNextOneTriesAgain)
{
    source->photos.erase(A);
    Outcome first, second, third;
    setExposure(A, 1.0f, first.done());
    core::undo(*workspace, A, second.done());
    settle();
    EXPECT_EQ(first.calls + second.calls, 2);
    EXPECT_EQ(first.error(), ErrorCode::NotFound);
    EXPECT_EQ(second.error(), ErrorCode::NotFound);
    EXPECT_NE(first.result->error().message.find("a.CR2"), std::string::npos);

    addPhoto(A);
    setExposure(A, 1.0f, third.done());
    settle();
    EXPECT_TRUE(third.succeeded());
    EXPECT_EQ(source->reads[A], 2);
    EXPECT_EQ(first.calls + second.calls, 2);
}

TEST_F(Workspace, RetryFromTheCompletionOfAFailedLoadStartsANewLoad)
{
    source->throws = true;
    Outcome again, other;
    setExposure(A, 1.0f, [&](const auto & result) {
        EXPECT_EQ(result.error().code, ErrorCode::IoFailure);
        source->throws = false;
        setExposure(A, 2.0f, again.done());
    });
    setExposure(A, 3.0f, other.done());
    settle();
    EXPECT_TRUE(again.succeeded());
    EXPECT_EQ(other.error(), ErrorCode::IoFailure);
    EXPECT_EQ(exposures(*workspace->find(A)), (std::vector<float>{0.0f, 2.0f}));
}

TEST_F(Workspace, PhotoWithoutACompleteProfileIsAFailedLoad)
{
    source->photos[A].own_profiles.clear();
    Outcome outcome;
    core::load(*workspace, A, outcome.done());
    settle();
    EXPECT_EQ(outcome.error(), ErrorCode::Unsupported);
    EXPECT_EQ(workspace->find(A), nullptr);
}

TEST_F(Workspace, CommandForTwoPhotosWaitsForBothLoadsInAnyOrder)
{
    for (const size_t first : {0u, 1u})
    {
        start();
        Outcome before, copy, after;
        setExposure(A, 1.0f, before.done());
        core::copySettings(*workspace, A, B, {param::exposure}, Actor::User, copy.done());
        setExposure(A, 2.0f, after.done());
        ASSERT_EQ(workers->waiting.size(), 2u);
        workers->runOne(first);
        workspace->runPending();
        EXPECT_EQ(copy.calls, 0);
        EXPECT_EQ(after.calls, 0);
        EXPECT_EQ(before.calls, first == 0 ? 1 : 0);
        workers->runOne();
        workspace->runPending();
        EXPECT_TRUE(copy.succeeded());
        EXPECT_TRUE(after.succeeded());
        EXPECT_EQ(workspace->find(B)->state()->tone.exposure, 1.0f);
        EXPECT_EQ(workspace->find(A)->state()->tone.exposure, 2.0f);
    }
}

TEST_F(Workspace, CommandForTwoPhotosFailsWhenOneCannotBeLoaded)
{
    source->photos.erase(B);
    for (const auto & [from, to] : {std::pair(A, B), std::pair(B, A)})
        for (const size_t first : {0u, 1u})
        {
            start();
            Outcome copy, after, of_failed;
            core::copySettings(*workspace, from, to, {param::exposure}, Actor::User, copy.done());
            setExposure(A, 2.0f, after.done());
            setExposure(B, 2.0f, of_failed.done());
            workers->runOne(first);
            workspace->runPending();
            settle();
            EXPECT_EQ(copy.calls, 1);
            EXPECT_EQ(copy.error(), ErrorCode::NotFound);
            EXPECT_NE(copy.result->error().message.find("b.CR2"), std::string::npos);
            EXPECT_EQ(of_failed.error(), ErrorCode::NotFound);
            EXPECT_TRUE(after.succeeded());
            EXPECT_EQ(exposures(*workspace->find(A)), (std::vector<float>{0.0f, 2.0f}));
        }
}

TEST_F(Workspace, CommandsInOppositeDirectionsDoNotBlockEachOther)
{
    Outcome outcomes[4];
    setExposure(A, 1.0f, outcomes[0].done());
    setExposure(B, 2.0f, outcomes[1].done());
    core::copySettings(*workspace, A, B, {param::exposure}, Actor::User, outcomes[2].done());
    core::copySettings(*workspace, B, A, {param::exposure}, Actor::User, outcomes[3].done());
    workers->runOne(1);
    settle();
    for (const Outcome & outcome : outcomes)
        EXPECT_TRUE(outcome.succeeded());
    EXPECT_EQ(exposures(*workspace->find(B)), (std::vector<float>{0.0f, 2.0f, 1.0f}));
    EXPECT_EQ(exposures(*workspace->find(A)), (std::vector<float>{0.0f, 1.0f}));
    EXPECT_FALSE(outcomes[3].result->value().changed);
}

TEST_F(Workspace, PickerKeepsItsPlaceWhileAnOpenSessionKeepsItsPreview)
{
    const uint64_t revision = loaded(A).revision();
    auto session = std::make_shared<core::EditSession>(workspace->begin(A, param::exposure, Actor::User).value());
    ASSERT_TRUE(session->set(param::exposure, 0.5f));

    Outcome picker, commit, other_photo;
    core::setWhiteBalanceFromPoint(*workspace, A, revision, {0.5f, 0.5f}, 0.01f, Actor::User, picker.done());
    core::commit(*workspace, session, commit.done());
    setExposure(B, 1.0f, other_photo.done());
    settle();
    ASSERT_EQ(renderer->probes.size(), 1u);
    EXPECT_EQ(picker.calls + commit.calls, 0);
    EXPECT_TRUE(other_photo.succeeded());
    EXPECT_EQ(session->preview()->tone.exposure, 0.5f);
    ASSERT_TRUE(session->set(param::exposure, 0.7f));
    EXPECT_EQ(session->preview()->tone.exposure, 0.7f);

    renderer->probes[0].done(Eigen::Vector3f(0.65f, 1.0f, 0.55f));
    EXPECT_EQ(picker.calls, 0);
    settle();
    EXPECT_TRUE(picker.succeeded());
    EXPECT_TRUE(commit.succeeded());
    const auto & entries = workspace->find(A)->history().entries();
    ASSERT_EQ(entries.size(), 3u);
    EXPECT_TRUE(entries[1].state->white_balance.custom);
    EXPECT_EQ(entries[1].state->tone.exposure, 0.0f);
    EXPECT_EQ(entries[2].state->tone.exposure, 0.7f);
    EXPECT_EQ(entries[2].state->white_balance.custom, entries[1].state->white_balance.custom);
}

TEST_F(Workspace, UndoTakesItsPlaceInTheQueue)
{
    Outcome undone, nothing_left;
    setExposure(A, 1.0f);
    setExposure(A, 2.0f);
    core::undo(*workspace, A, undone.done());
    setExposure(A, 3.0f);
    settle();
    EXPECT_TRUE(undone.result->value().changed);
    EXPECT_EQ(exposures(*workspace->find(A)), (std::vector<float>{0.0f, 1.0f, 3.0f}));

    core::goTo(*workspace, A, 0, nullptr);
    core::undo(*workspace, A, nothing_left.done());
    settle();
    EXPECT_TRUE(nothing_left.succeeded());
    EXPECT_FALSE(nothing_left.result->value().changed);
}

TEST_F(Workspace, LeastRecentlyUsedDocumentIsReleased)
{
    start({.max_documents = 2});
    loaded(A);
    loaded(B);
    workspace->find(A);
    loaded(C);
    workspace->runPending();
    EXPECT_NE(workspace->find(A), nullptr);
    EXPECT_EQ(workspace->find(B), nullptr);
    EXPECT_NE(workspace->find(C), nullptr);
}

TEST_F(Workspace, DocumentInUseIsNotReleased)
{
    start({.max_documents = 0});
    core::load(*workspace, A, nullptr);
    core::setWhiteBalanceFromPoint(*workspace, A, 0, {}, 0.1f, Actor::User, nullptr);
    std::optional<core::EditSession> session;
    core::load(*workspace, A, [&](const auto &) { session = workspace->begin(A, param::exposure, Actor::User).value(); });
    settle();
    EXPECT_NE(workspace->find(A), nullptr) << "open session";

    const uint64_t revision = workspace->find(A)->revision();
    core::setWhiteBalanceFromPoint(*workspace, A, revision, {0.5f, 0.5f}, 0.01f, Actor::User, nullptr);
    settle();
    session.reset();
    settle();
    EXPECT_NE(workspace->find(A), nullptr) << "waiting command";

    renderer->probes.at(0).done(Eigen::Vector3f(0.6f, 1.0f, 0.6f));
    settle();
    ASSERT_NE(workspace->find(A), nullptr) << "unsaved change";
    EXPECT_EQ(workspace->unsavedPhotos(), std::vector{A});

    now += 1s;
    workspace->runPending();
    ASSERT_EQ(workers->waiting.size(), 1u);
    EXPECT_NE(workspace->find(A), nullptr) << "running save";
    settle();
    EXPECT_EQ(workspace->find(A), nullptr);
}

TEST_F(Workspace, RevisionFromBeforeAReloadIsRejected)
{
    start({.max_documents = 1});
    const uint64_t before = loaded(A).revision();
    loaded(B);
    ASSERT_EQ(workspace->find(A), nullptr);
    const uint64_t after = loaded(A).revision();
    EXPECT_GT(after, before);

    Outcome stale, unknown, current;
    core::setWhiteBalanceFromPoint(*workspace, A, before, {0.5f, 0.5f}, 0.01f, Actor::Ai, stale.done());
    core::setWhiteBalanceFromPoint(*workspace, A, after + 1, {0.5f, 0.5f}, 0.01f, Actor::Ai, unknown.done());
    core::setWhiteBalanceFromPoint(*workspace, A, after, {0.5f, 0.5f}, 0.01f, Actor::Ai, current.done());
    settle();
    EXPECT_EQ(stale.error(), ErrorCode::StaleRevision);
    EXPECT_EQ(unknown.error(), ErrorCode::StaleRevision);
    ASSERT_EQ(renderer->probes.size(), 1u);
    renderer->probes[0].done(Eigen::Vector3f(0.6f, 1.0f, 0.6f));
    settle();
    EXPECT_TRUE(current.succeeded());
}

TEST_F(Workspace, SessionNeedsALoadedPhoto)
{
    EXPECT_EQ(workspace->begin(A, param::exposure, Actor::User).error().code, ErrorCode::NotFound);
    loaded(A);
    EXPECT_TRUE(workspace->begin(A, param::exposure, Actor::User));
}

TEST_F(Workspace, OnlyTheFirstFinishOfACommandCounts)
{
    Outcome outcome;
    workspace->submit({A}, [](core::Command & command) {
        command.finish(CommandResult{true, 7});
        command.finish(CommandResult{false, 8});
    }, outcome.done());
    settle();
    EXPECT_EQ(outcome.calls, 1);
    EXPECT_EQ(outcome.result->value().revision, 7u);
}

TEST_F(Workspace, EveryCommandIsCompletedOnceWhenTheWorkspaceIsDestroyed)
{
    loaded(A);
    Outcome running, behind, loading, two_photos, submitted_late;
    core::Workspace & closing = *workspace;
    core::setWhiteBalanceFromPoint(*workspace, A, workspace->find(A)->revision(), {}, 0.1f, Actor::User,
                                   running.done());
    workspace->runPending();
    setExposure(A, 1.0f, behind.done());
    setExposure(B, 1.0f, [&](auto result) {
        loading.done()(std::move(result));
        core::load(closing, B, submitted_late.done());
    });
    core::copySettings(*workspace, A, B, {param::exposure}, Actor::User, two_photos.done());
    workspace.reset();
    for (const Outcome * outcome : {&running, &behind, &loading, &two_photos, &submitted_late})
    {
        EXPECT_EQ(outcome->calls, 1);
        EXPECT_EQ(outcome->error(), ErrorCode::Cancelled);
    }

    workers->runOne();
    renderer->probes.at(0).done(Eigen::Vector3f(0.6f, 1.0f, 0.6f));
    EXPECT_EQ(running.calls + loading.calls, 2);
}

TEST_F(Workspace, CloseCancelsWhatWaitsAndRunsAndSavesTheRest)
{
    loaded(A);
    Outcome running, behind, loading, after_close;
    core::setWhiteBalanceFromPoint(*workspace, A, workspace->find(A)->revision(), {}, 0.1f, Actor::User,
                                   running.done());
    workspace->runPending();
    setExposure(A, 1.0f, behind.done());
    setExposure(B, 1.0f, loading.done());
    workspace->close();
    setExposure(A, 2.0f, after_close.done());
    EXPECT_FALSE(workspace->isClosed());
    settle();
    EXPECT_TRUE(workspace->isClosed());
    EXPECT_EQ(running.error(), ErrorCode::Cancelled);
    EXPECT_EQ(loading.error(), ErrorCode::Cancelled);
    EXPECT_EQ(after_close.error(), ErrorCode::Cancelled);
    EXPECT_TRUE(behind.succeeded());
    EXPECT_EQ(running.calls + loading.calls + after_close.calls, 3);
    EXPECT_TRUE(files->files.contains(editOf(A)));
    EXPECT_FALSE(files->files.contains(editOf(B)));

    renderer->probes.at(0).done(Eigen::Vector3f(0.6f, 1.0f, 0.6f));
    settle();
    EXPECT_EQ(running.calls, 1);
    EXPECT_FALSE(workspace->find(A)->state()->white_balance.custom);
}

TEST_F(Workspace, NewProfileListIsReported)
{
    loaded(A);
    setExposure(B, 1.0f);
    core::apply(*workspace, C, {{{param::profile, "Neutral look@1"}}}, param::profile, Actor::User, nullptr);
    settle();
    const auto typesFor = [this](const model::PhotoId & photo) {
        std::set<EventType> result;
        for (const core::Event & event : events)
            if (event.photo == photo)
                result.insert(event.type);
        return result;
    };

    events.clear();
    workspace->setProfileStore(store());
    workspace->runPending();
    EXPECT_TRUE(events.empty());

    workspace->setProfileStore(store({STANDARD}));
    workspace->runPending();
    EXPECT_EQ(typesFor(A), (std::set{EventType::ProfilesChanged}));
    EXPECT_EQ(typesFor(B), (std::set{EventType::ProfilesChanged}));
    EXPECT_EQ(typesFor(C), (std::set{EventType::ProfilesChanged, EventType::ProfileMissing}))
        << "both profiles have the same content";

    events.clear();
    const uint64_t revision = workspace->find(B)->revision();
    workspace->setProfileStore(store({}));
    workspace->runPending();
    EXPECT_EQ(typesFor(A), (std::set{EventType::ProfilesChanged, EventType::EditChanged}));
    EXPECT_EQ(typesFor(B), (std::set{EventType::ProfilesChanged, EventType::ProfileMissing}));
    EXPECT_EQ(workspace->find(B)->revision(), revision);

    events.clear();
    auto changed = std::make_shared<FakeStore>();
    changed->add(STANDARD, cameraProfile({0.6f, 1.0f, 0.6f}));
    workspace->setProfileStore(changed);
    workspace->runPending();
    EXPECT_TRUE(typesFor(B).contains(EventType::ImageChanged));
    EXPECT_TRUE(typesFor(C).contains(EventType::ImageChanged));
    EXPECT_EQ(workspace->find(B)->revision(), revision);
}

TEST_F(Workspace, ListenerCanSubmitAndUnsubscribe)
{
    Outcome from_listener;
    int calls = 0, subscription = 0;
    subscription = workspace->subscribe([&](const core::Event &) {
        ++calls;
        workspace->unsubscribe(subscription);
        core::undo(*workspace, A, from_listener.done());
    });
    setExposure(A, 1.0f);
    setExposure(A, 2.0f);
    settle();
    EXPECT_EQ(calls, 1);
    EXPECT_TRUE(from_listener.succeeded());
}
