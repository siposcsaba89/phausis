#include <core/file_changes.h>
#include <core/jpeg_pairs.h>
#include <core/photo_changes.h>
#include <core/photo_names.h>
#include <core/photo_search.h>
#include "workspace_support.h"

namespace
{
const model::PhotoId LONE{"D:/photos/lone.JPG"};
const fs::path MARK_OF_LONE = "D:/photos/lone.JPG.pixellight.json";

class LoneJpegs : public WorkspaceTest
{
protected:
    LoneJpegs()
    {
        addLone(LONE);
    }

    void addLone(const model::PhotoId & photo)
    {
        model::PhotoInfo info = photoInfo();
        info.is_finished = true;
        addPhoto(photo, info);
    }

    void rate(const model::PhotoId & photo, int rating)
    {
        ASSERT_TRUE(core::startMarking(*workspace, {photo}, {.rating = rating}));
        waitForSave();
    }

    model::Result<core::MovedFiles> resultOf(const model::Result<uint64_t> & job)
    {
        settle();
        return workspace->jobs().find(job.value())->items.at(0).result.value().transform(
            [](const core::JobResult & result) { return result.moved; });
    }

    model::Result<core::MovedFiles> rename(const model::PhotoId & photo, const std::string & name)
    {
        std::optional<model::Result<core::MovedFiles>> result;
        core::renamePhoto(*workspace, photo, name, [&](model::Result<core::MovedFiles> moved) { result = std::move(moved); });
        settle();
        return result.value();
    }

    void expectRefused(const model::Result<core::MovedFiles> & result, ErrorCode code, const std::map<fs::path, std::string> & before)
    {
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().code, code) << result.error().message;
        EXPECT_EQ(files->files, before);
    }

    std::vector<std::string> listed(const fs::path & folder, bool is_inside = false)
    {
        std::vector<std::string> names;
        for (const core::ListedPhoto & photo : core::EditFiles(files, FALLBACK).listPhotos(folder, is_inside).value())
            names.push_back(core::toUtf8(photo.photo.path.filename()));
        return names;
    }

    bool has(const fs::path & file) const
    {
        return files->files.contains(file);
    }
};

using Names = std::vector<std::string>;
}

TEST_F(LoneJpegs, OnlyThoseWithoutARawFileAreListed)
{
    for (const char * name : {"a.JPG", "B.jpg", "fuji.RAF", "fuji.JPG", "other.jpeg", "x.png", "JPEG/a.jpg", "JPEG/alone.jpg",
             "Export/a.jpg", "Export/a (2).jpg", "sub/a.jpg"})
        files->files[fs::path("D:/photos") / name] = "x";
    EXPECT_EQ(listed("D:/photos"), (Names{"a.CR2", "b.CR2", "c.CR2", "lone.JPG", "other.jpeg"}));
    EXPECT_EQ(listed("D:/photos/JPEG"), Names{"alone.jpg"});
    EXPECT_EQ(listed("D:/photos/Export", true), Names{"a (2).jpg"});
    EXPECT_EQ(listed("D:/photos/Export"), (Names{"a (2).jpg", "a.jpg"}));
    EXPECT_EQ(listed("D:/photos/sub", true), Names{"a.jpg"});
}

TEST_F(LoneJpegs, AMarkIsStoredButNeverAnEdit)
{
    rate(LONE, 4);
    ASSERT_TRUE(has(MARK_OF_LONE));
    EXPECT_FALSE(files->files[MARK_OF_LONE].contains("state")) << files->files[MARK_OF_LONE];
    const std::string stored = files->files[MARK_OF_LONE];

    Outcome changed, undone, copied, cropped;
    setExposure(LONE, 1.0f, changed.done());
    core::undo(*workspace, LONE, undone.done());
    core::copySettings(*workspace, LONE, A, {param::exposure}, {Actor::User}, copied.done());
    core::setCrop(*workspace, LONE, 0, {0.0f, 0.0f, 0.5f, 0.5f}, {Actor::User}, cropped.done());
    waitForSave();
    for (const Outcome * outcome : {&changed, &undone, &copied, &cropped})
        EXPECT_EQ(outcome->error(), ErrorCode::Unsupported);
    EXPECT_FALSE(workspace->begin(LONE, param::exposure, Actor::User));
    EXPECT_EQ(files->files[MARK_OF_LONE], stored);
    EXPECT_FALSE(loaded(LONE).hasEdit());

    start();
    EXPECT_EQ(loaded(LONE).mark().rating, 4);
    const auto photos = core::EditFiles(files, FALLBACK).listPhotos("D:/photos").value();
    const auto lone = std::ranges::find(photos, LONE, &core::ListedPhoto::photo);
    EXPECT_EQ(lone->mark.rating, 4);
    EXPECT_FALSE(lone->has_edit || lone->is_edited);
}

TEST_F(LoneJpegs, AGroupChangesTheRawPhotos)
{
    const uint64_t number = core::startChange(*workspace, {A, LONE}, Actor::User,
        [](core::Workspace & workspace, model::PhotoId photo, core::Origin origin, core::CommandDone done) {
            core::apply(workspace, std::move(photo), {{{param::exposure, 1.0f}}}, param::exposure, origin, std::move(done));
        });
    waitForSave();
    const core::Job & job = *workspace->jobs().find(number);
    EXPECT_TRUE(job.items[0].result->has_value());
    EXPECT_EQ(job.items[1].result->error().code, ErrorCode::Unsupported);
    EXPECT_FALSE(has(MARK_OF_LONE));
}

TEST_F(LoneJpegs, AMoveTakesItsOwnFiles)
{
    rate(LONE, 3);
    files->files["D:/photos/lone.JPG.xmp"] = files->files["D:/photos/lone.xmp"] = "xmp";
    const auto moved = resultOf(core::startMoving(*workspace, {LONE}, "D:/other"));
    ASSERT_TRUE(moved) << moved.error().message;
    EXPECT_TRUE(moved->isComplete());
    for (const char * name : {"lone.JPG", "lone.JPG.pixellight.json", "lone.JPG.xmp", "lone.xmp"})
    {
        EXPECT_TRUE(has(fs::path("D:/other") / name)) << name;
        EXPECT_FALSE(has(fs::path("D:/photos") / name)) << name;
    }
    source->photos[{"D:/other/lone.JPG"}] = source->photos[LONE];
    EXPECT_EQ(loaded({"D:/other/lone.JPG"}).mark().rating, 3);

    const auto to_drive = resultOf(core::startMoving(*workspace, {{"D:/other/lone.JPG"}}, "E:/card"));
    ASSERT_TRUE(to_drive) << to_drive.error().message;
    EXPECT_TRUE(has("E:/card/lone.JPG") && has("E:/card/lone.JPG.pixellight.json") && has("E:/card/lone.xmp"));
    EXPECT_FALSE(has("D:/other/lone.JPG"));
}

TEST_F(LoneJpegs, ASideFileOfAnotherPhotoStays)
{
    files->files["D:/photos/lone.mp4"] = files->files["D:/photos/lone.jpeg"] = "x";
    files->files["D:/photos/lone.xmp"] = "xmp";
    const auto renamed = rename(LONE, "beach");
    ASSERT_TRUE(renamed) << renamed.error().message;
    EXPECT_TRUE(has("D:/photos/beach.JPG") && has("D:/photos/lone.mp4") && has("D:/photos/lone.jpeg"));
    ASSERT_EQ(renamed->left.size(), 1u);
    EXPECT_EQ(renamed->left[0].file, "D:/photos/lone.xmp");
}

TEST_F(LoneJpegs, WithANewRawFileItIsNoPhotoOfItsOwn)
{
    const model::PhotoId raw{"D:/photos/lone.CR2"};
    rate(LONE, 5);
    addPhoto(raw);
    const auto before = files->files;
    expectRefused(resultOf(core::startMoving(*workspace, {LONE}, "D:/other")), ErrorCode::InvalidValue, before);
    expectRefused(resultOf(core::startRecycling(*workspace, {LONE})), ErrorCode::InvalidValue, before);
    expectRefused(rename(LONE, "beach"), ErrorCode::InvalidValue, before);

    const auto moved = resultOf(core::startMoving(*workspace, {raw}, "D:/other"));
    ASSERT_TRUE(moved) << moved.error().message;
    EXPECT_TRUE(has("D:/other/lone.CR2") && has(LONE.path) && has(MARK_OF_LONE));
    ASSERT_EQ(moved->left.size(), 1u);
    EXPECT_EQ(moved->left[0].file, LONE.path);

    start();
    addPhoto(raw);
    Outcome outcome;
    core::load(*workspace, LONE, outcome.done());
    settle();
    EXPECT_EQ(outcome.error(), ErrorCode::InvalidValue);
}

TEST_F(LoneJpegs, NeverLooksLikeTheJpegOfAnotherPhoto)
{
    files->files["D:/other/lone.CR2"] = files->files["D:/tidied/lone.arw"] = "of somebody else";
    files->files["D:/full/lone.JPG"] = files->files["E:/card/lone.nef"] = "of somebody else";
    const auto before = files->files;
    for (const char * folder : {"D:/other", "D:/tidied/JPEG", "D:/full", "E:/card"})
        expectRefused(resultOf(core::startMoving(*workspace, {LONE}, folder)), ErrorCode::AlreadyExists, before);
    expectRefused(rename(LONE, "A"), ErrorCode::AlreadyExists, before);
}

TEST_F(LoneJpegs, RecyclingTakesTheMark)
{
    rate(LONE, 1);
    ASSERT_TRUE(resultOf(core::startRecycling(*workspace, {LONE})));
    EXPECT_TRUE(files->recycled.contains(LONE.path) && files->recycled.contains(MARK_OF_LONE));
    EXPECT_EQ(files->recycled.size(), 2u);
}

TEST_F(LoneJpegs, AGroupGetsNamesThatNoRawPhotoHas)
{
    const model::PhotoId first{"D:/photos/IMG_1.JPG"}, second{"D:/photos/IMG_2.JPG"};
    addLone(first);
    addLone(second);
    files->files["D:/photos/IMG_1.jpeg"] = "another one";
    files->files["D:/photos/trip_1.CR2"] = "raw";
    std::vector<core::PlannedName> plan;
    core::readNameFacts(*workspace, {{first}, {second}}, false, nullptr, nullptr, [&](const model::Result<core::NameFacts> & facts) {
        plan = core::planNames(facts.value(), {.has_date = false, .place = "trip"}).value();
    });
    settle();
    ASSERT_EQ(plan.size(), 2u);
    EXPECT_EQ(plan[0].new_photo.path, "D:/photos/trip_1 (2).JPG");
    EXPECT_EQ(plan[1].new_photo.path, "D:/photos/trip_2.JPG");
    const auto job = core::startRenaming(*workspace, plan);
    ASSERT_TRUE(job);
    settle();
    EXPECT_TRUE(has("D:/photos/trip_1 (2).JPG") && has("D:/photos/trip_2.JPG") && has("D:/photos/IMG_1.jpeg"));
    ASSERT_TRUE(core::startUndo(*workspace, workspace->jobs().find(*job)->group));
    settle();
    EXPECT_TRUE(has(first.path) && has(second.path));
}

TEST_F(LoneJpegs, TheSearchTellsThemApart)
{
    const auto search = [&](std::optional<bool> is_jpeg) {
        size_t count = 0;
        core::searchPhotos(*workspace, {.folder = "D:/photos", .filter = {.is_jpeg = is_jpeg}}, 1s,
            [&](const auto & found) { count = found.value().photos.size(); });
        settle();
        return count;
    };
    EXPECT_EQ(search({}), 4u);
    EXPECT_EQ(search(true), 1u);
    EXPECT_EQ(search(false), 3u);
}
