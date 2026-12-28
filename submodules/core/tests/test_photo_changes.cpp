#include <core/command_list.h>
#include <core/photo_changes.h>
#include "workspace_support.h"

namespace
{
const model::PhotoId MISSING{testPath("D:/photos/missing.CR2")};

class PhotoChanges : public WorkspaceTest
{
protected:
    const core::Job & job(uint64_t number)
    {
        return *workspace->jobs().find(number);
    }

    core::GroupId copyExposure(const model::PhotoId & from, std::vector<model::PhotoId> photos)
    {
        uint64_t number = 0;
        core::startCopy(*workspace, from, std::move(photos), {param::exposure}, Actor::User,
            [&](model::Result<uint64_t> result) { number = result.value(); });
        settle();
        return job(number).group;
    }

    std::vector<bool> undo(core::GroupId group)
    {
        return changedPhotos(core::startUndo(*workspace, group).value());
    }

    std::vector<bool> changedPhotos(uint64_t number)
    {
        settle();
        std::vector<bool> result;
        for (const core::JobItem & item : job(number).items)
            result.push_back(item.result->value().changed);
        return result;
    }

    uint64_t rate(std::vector<model::PhotoId> photos, core::MarkPatch patch)
    {
        const uint64_t number = core::startMarking(*workspace, std::move(photos), patch).value();
        settle();
        return number;
    }

    core::ListedPhoto listed(const model::PhotoId & photo)
    {
        core::ListedPhoto found;
        core::listPhotos(*workspace, testPath("D:/photos"), [&](const auto & photos) {
            found = *std::ranges::find(photos.value(), photo, &core::ListedPhoto::photo);
        });
        settle();
        return found;
    }

    float exposure(const model::PhotoId & photo)
    {
        return loaded(photo).state()->tone.exposure;
    }
};

using Changed = std::vector<bool>;
}

TEST_F(PhotoChanges, CopyUsesTheSettingsFromItsStartAndGoesOnAfterAFailure)
{
    setExposure(A, 1.0f);
    uint64_t number = 0;
    core::startCopy(*workspace, A, {B, MISSING, C, B}, {param::exposure}, Actor::User,
        [&](model::Result<uint64_t> result) { number = result.value(); });
    setExposure(A, 2.0f);
    settle();
    ASSERT_EQ(job(number).items.size(), 3u);
    EXPECT_EQ(job(number).items[1].result->error().code, ErrorCode::NotFound);
    EXPECT_EQ(exposure(B), 1.0f);
    EXPECT_EQ(exposure(C), 1.0f);
    EXPECT_EQ(loaded(B).history().current().group, job(number).group);
    EXPECT_EQ(loaded(B).history().current().label, loaded(C).history().current().label);

    bool failed = false;
    core::startCopy(*workspace, MISSING, {B}, {param::exposure}, Actor::User,
        [&](const model::Result<uint64_t> & result) { failed = !result; });
    settle();
    EXPECT_TRUE(failed);
}

TEST_F(PhotoChanges, OnlySomePhotosAreLoadedAtOnceAndCancelKeepsTheOthersUnchanged)
{
    std::vector<model::PhotoId> photos;
    for (int i = 0; i < 40; ++i)
    {
        photos.push_back({testPath(std::format("D:/photos/many{:02}.CR2", i))});
        addPhoto(photos.back());
    }
    const uint64_t number = core::startChange(*workspace, photos, Actor::User,
        [](core::Workspace & workspace, model::PhotoId photo, core::Origin origin, core::CommandDone done) {
            core::apply(workspace, photo, {{{param::exposure, 1.0f}}}, param::exposure, origin, std::move(done));
        });
    workspace->runPending();
    EXPECT_EQ(workers->waiting.size(), 16u);
    workers->runOne();
    workspace->runPending();
    ASSERT_TRUE(workspace->jobs().cancel(number));
    EXPECT_FALSE(core::startUndo(*workspace, job(number).group)) << "photos are still being changed";
    settle();
    ASSERT_TRUE(job(number).isFinished());
    size_t changed = 0;
    for (const core::JobItem & item : job(number).items)
    {
        EXPECT_EQ(exposure(item.photo), *item.result ? 1.0f : 0.0f);
        changed += item.result->has_value();
    }
    EXPECT_EQ(changed, 17u);
    EXPECT_EQ(undo(job(number).group), Changed(17, true));
    EXPECT_EQ(exposure(photos[0]), 0.0f);
}

TEST_F(PhotoChanges, UndoSkipsPhotosThatWereChangedSinceThen)
{
    setExposure(A, 1.0f);
    const core::GroupId first = copyExposure(A, {A, B, C});
    setExposure(C, 3.0f);
    EXPECT_EQ(undo(first), (Changed{true, false})) << "nothing was changed on A";
    EXPECT_EQ(exposure(A), 1.0f);
    EXPECT_EQ(exposure(B), 0.0f);
    EXPECT_EQ(exposure(C), 3.0f);
    EXPECT_EQ(undo(first), (Changed{false, false}));
    EXPECT_EQ(changedPhotos(core::startRedo(*workspace, first).value()), (Changed{true, false}));
    EXPECT_EQ(exposure(B), 1.0f);

    core::undo(*workspace, C, nullptr);
    EXPECT_EQ(undo(first), (Changed{true, true}));
    EXPECT_EQ(exposure(C), 0.0f);
}

TEST_F(PhotoChanges, GroupOfAnEarlierRunIsNotKnown)
{
    setExposure(A, 1.0f);
    const core::GroupId group = copyExposure(A, {B});
    waitForSave();
    start();
    ASSERT_EQ(loaded(B).history().current().group, group);
    EXPECT_EQ(core::startUndo(*workspace, group).error().code, ErrorCode::NotFound);
    EXPECT_EQ(core::startUndo(*workspace, core::GroupId::None).error().code, ErrorCode::NotFound);
}

TEST_F(PhotoChanges, RatingIsSavedWithoutAnEdit)
{
    const uint64_t revision = loaded(A).revision();
    rate({A}, {.rating = 4});
    rate({A}, {.flag = core::Flag::Rejected});
    const core::Mark mark{4, core::Flag::Rejected};
    EXPECT_EQ(listed(A).mark, mark) << "before it is saved";
    EXPECT_EQ(count(EventType::EditChanged), 0);
    EXPECT_EQ(loaded(A).revision(), revision);
    waitForSave();
    EXPECT_TRUE(files->files.contains(editOf(A)));
    EXPECT_TRUE(workspace->unsavedPhotos().empty());

    start();
    const std::map<model::PhotoId, int> reads = source->reads;
    EXPECT_EQ(listed(A).mark, mark);
    EXPECT_FALSE(listed(A).has_edit);
    EXPECT_EQ(source->reads, reads);
    workspace->setProfileStore(store({NEUTRAL}));
    EXPECT_EQ(loaded(A).mark(), mark);
    EXPECT_FALSE(loaded(A).hasEdit());
    EXPECT_NE(loaded(A).state()->profile, STANDARD.id) << "a rating does not freeze the default";

    setExposure(A, 1.0f);
    copyExposure(A, {B});
    waitForSave();
    start();
    EXPECT_TRUE(listed(A).has_edit);
    EXPECT_EQ(listed(A).mark, mark);
    EXPECT_EQ(listed(B).mark, core::Mark());
    EXPECT_EQ(exposures(loaded(A)), (std::vector<float>{0.0f, 1.0f}));
}

TEST_F(PhotoChanges, RatingHasItsOwnUndo)
{
    rate({A}, {.rating = 1});
    const core::GroupId group = job(rate({A, B, C}, {.rating = 5})).group;
    setExposure(A, 1.0f);
    rate({C}, {.rating = 2});
    EXPECT_EQ(undo(group), (Changed{true, true, false}));
    EXPECT_EQ(loaded(A).mark().rating, 1);
    EXPECT_EQ(exposure(A), 1.0f);
    EXPECT_EQ(loaded(B).mark(), core::Mark());
    EXPECT_EQ(loaded(C).mark().rating, 2);
    EXPECT_EQ(changedPhotos(core::startRedo(*workspace, group).value()), (Changed{true, true, false}));
    EXPECT_EQ(loaded(A).mark().rating, 5);
}

TEST_F(PhotoChanges, RatingAndEditOfAnotherProgramAreBothKept)
{
    setExposure(A, 1.0f);
    rate({A}, {.rating = 3});
    waitForSave();
    const std::string rated = files->files[editOf(A)];
    rate({A}, {.rating = 4});
    waitForSave();

    files->files[editOf(A)] = rated;
    setExposure(A, 2.0f);
    waitForSave();
    EXPECT_EQ(loaded(A).mark().rating, 3) << "only the edit was changed here";
    EXPECT_EQ(exposures(loaded(A)), (std::vector<float>{0.0f, 1.0f, 2.0f, 1.0f}));

    rate({B}, {.rating = 1});
    waitForSave();
    std::string & text = files->files[editOf(B)];
    text.replace(text.find("\"rating\": 1"), 11, "\"rating\": 2");
    rate({B}, {.rating = 5});
    waitForSave();
    EXPECT_EQ(loaded(B).mark().rating, 5);
    EXPECT_NE(files->files[editOf(B)].find("\"rating\": 5"), std::string::npos);
    EXPECT_FALSE(loaded(B).hasEdit());
}
