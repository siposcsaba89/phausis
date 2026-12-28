#include <cstdlib>
#include <fstream>
#include <core/file_changes.h>
#include <core/photo_changes.h>
#include "workspace_support.h"

namespace
{
using core::MovedFiles;
using core::PairDoubt;

const fs::path JPEG = testPath("D:/photos/a.JPG");
const model::PhotoId NEW{testPath("D:/other/a.CR2")}, RENAMED{testPath("D:/photos/beach.CR2")};
const model::CaptureTime NOON{std::chrono::local_days(std::chrono::year(2020) / 5 / 17) + 12h};
const int64_t SECOND = std::chrono::duration_cast<fs::file_time_type::duration>(1s).count();

class FileChanges : public WorkspaceTest
{
protected:
    FileChanges()
    {
        model::PhotoInfo info = photoInfo();
        info.metadata.capture_time = NOON;
        source->photos[NEW] = source->photos[RENAMED] = source->photos[A] = info;
    }

    void addJpeg(const fs::path & file = JPEG)
    {
        files->files[file] = "jpeg";
        source->jpegs[file].metadata = source->photos[A].metadata;
    }

    void addEdit()
    {
        setExposure(A, 1.0f);
        waitForSave();
        ASSERT_TRUE(files->files.contains(editOf(A)));
    }

    model::Result<MovedFiles> rename(const std::string & name)
    {
        std::optional<model::Result<MovedFiles>> result;
        core::renamePhoto(*workspace, A, name, [&](model::Result<MovedFiles> moved) { result = std::move(moved); });
        settle();
        return result.value();
    }

    /// Until the work waits that a cancel does not stop.
    void startFilesMoving()
    {
        workspace->runPending();
        workers->runOne();
        workspace->runPending();
        ASSERT_EQ(workers->waiting.size(), 1u);
    }

    model::Result<core::JobResult> finish(const model::Result<uint64_t> & job)
    {
        settle();
        return workspace->jobs().find(job.value())->items.at(0).result.value();
    }

    model::Result<MovedFiles> move(const fs::path & folder = testPath("D:/other"))
    {
        return finish(core::startMoving(*workspace, {A}, folder)).transform([](const core::JobResult & result) { return result.moved; });
    }

    model::Result<MovedFiles> recycle()
    {
        return finish(core::startRecycling(*workspace, {A})).transform([](const core::JobResult & result) { return result.moved; });
    }

    void expectRefused(const std::function<model::Result<MovedFiles>()> & change, ErrorCode code)
    {
        const auto before = files->files;
        const auto result = change();
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().code, code) << result.error().message;
        EXPECT_EQ(files->files, before);
        EXPECT_EQ(count(EventType::PhotoMoved), 0);
    }

    void expectRefusedNow(const std::function<model::Result<MovedFiles>()> & change, ErrorCode code)
    {
        events.clear();
        expectRefused(change, code);
    }

    std::optional<PairDoubt> doubtOfA()
    {
        core::JpegPairs pairs(files, source, services().exports);
        const auto found = pairs.find(testPath("D:/photos"));
        EXPECT_EQ(found->size(), 1u);
        return found->at(0).doubt;
    }
};
}

TEST_F(FileChanges, MoveTakesEditSidecarsAndTheCamerasJpeg)
{
    addEdit();
    addJpeg();
    files->files[testPath("D:/photos/a.xmp")] = files->files[testPath("D:/photos/a.CR2.xmp")] = "xmp";
    files->files[testPath("D:/photos/a.CR2.pp3")] = "pp3";
    const uint64_t revision = loaded(A).revision();
    const auto moved = move();
    ASSERT_TRUE(moved) << moved.error().message;
    EXPECT_EQ(moved->photo, NEW.path);
    EXPECT_EQ(moved->others.size(), 4u);
    ASSERT_EQ(moved->left.size(), 1u);
    EXPECT_EQ(moved->left[0].file, testPath("D:/photos/a.CR2.pp3"));
    EXPECT_TRUE(moved->isComplete());
    for (const char * name : {"a.CR2", "a.CR2.pixellight.json", "a.JPG", "a.xmp", "a.CR2.xmp"})
    {
        EXPECT_TRUE(files->files.contains(fs::path(testPath("D:/other")) / name)) << name;
        EXPECT_FALSE(files->files.contains(fs::path(testPath("D:/photos")) / name)) << name;
    }
    ASSERT_EQ(count(EventType::PhotoMoved), 1);
    const auto event = std::ranges::find(events, EventType::PhotoMoved, &core::Event::type);
    EXPECT_EQ(event->photo, A);
    EXPECT_EQ(event->new_photo, NEW);
    EXPECT_EQ(workspace->find(A), nullptr);
    EXPECT_EQ(loaded(NEW).state()->tone.exposure, 1.0f);
    EXPECT_GT(loaded(NEW).revision(), revision);
}

TEST_F(FileChanges, AnOldEditThatACrashHasLeftGoesWithItsPhoto)
{
    addEdit();
    const fs::path old = editOf(A) += ".pixellight-old", new_old = editOf(NEW) += ".pixellight-old";
    files->files[old] = "old";
    ASSERT_TRUE(move());
    EXPECT_FALSE(files->files.contains(old));
    EXPECT_EQ(files->files.at(new_old), "old");
    EXPECT_EQ(loaded(NEW).state()->tone.exposure, 1.0f);
}

TEST_F(FileChanges, RenameKeepsTheEndings)
{
    addEdit();
    addJpeg();
    files->files[testPath("D:/photos/a.CR2.xmp")] = "xmp";
    const auto renamed = rename("beach");
    ASSERT_TRUE(renamed) << renamed.error().message;
    EXPECT_EQ(renamed->photo, RENAMED.path);
    for (const char * name : {"beach.CR2", "beach.CR2.pixellight.json", "beach.JPG", "beach.CR2.xmp"})
        EXPECT_TRUE(files->files.contains(fs::path(testPath("D:/photos")) / name)) << name;
    EXPECT_EQ(loaded(RENAMED).state()->tone.exposure, 1.0f);
}

TEST_F(FileChanges, ACrashOrFailureAtAnyStepLosesNothing)
{
    addEdit();
    addJpeg();
    files->files[testPath("D:/photos/a.xmp")] = "xmp";
    const auto before = files->files;
    for (const bool crash : {true, false})
        for (int step = 0; step < 6; ++step)
        {
            SCOPED_TRACE(std::format("{} {}", crash ? "crash" : "failure", step));
            files->files = before;
            events.clear();
            start();
            loaded(A);
            files->changes = 0;
            files->fail_at = step;
            files->fail_from_there = crash;
            const auto moved = move();
            files->fail_at.reset();
            const bool is_there = files->files.contains(NEW.path);
            EXPECT_NE(is_there, files->files.contains(A.path));
            EXPECT_EQ(is_there, moved.has_value());
            EXPECT_EQ(is_there, step > 2);
            if (moved)
                EXPECT_FALSE(moved->isComplete());
            else if (!crash)
                EXPECT_EQ(files->files, before);
            for (const char * name : {"a.JPG", "a.xmp"})
                EXPECT_NE(files->files.contains(fs::path(testPath("D:/other")) / name), files->files.contains(fs::path(testPath("D:/photos")) / name));
            start();
            EXPECT_EQ(loaded(is_there ? NEW : A).state()->tone.exposure, 1.0f);
        }
}

TEST_F(FileChanges, NothingIsReplaced)
{
    addEdit();
    addJpeg();
    for (const char * name : {"a.CR2", "a.JPG", "a.CR2.pixellight.json"})
    {
        SCOPED_TRACE(name);
        files->files[fs::path(testPath("D:/other")) / name] = "of somebody else";
        expectRefused([&] { return move(); }, ErrorCode::AlreadyExists);
        files->files.erase(fs::path(testPath("D:/other")) / name);
    }
    files->files[testPath("E:/other/a.JPG")] = "of somebody else";
    expectRefused([&] { return move(testPath("E:/other")); }, ErrorCode::AlreadyExists);
    expectRefused([&] { return rename("A"); }, ErrorCode::AlreadyExists);
    expectRefused([&] { return rename("b"); }, ErrorCode::AlreadyExists);
    EXPECT_EQ(workspace->find(A)->state()->tone.exposure, 1.0f);
}

TEST_F(FileChanges, NamesThatWouldMakeTrouble)
{
    for (const char * name : {"", ".", "..", "x.", "x ", " x", ".x", "a/b", "a\\b", "C:x", "x:stream", "x?", "x\ny", "nul", "COM1",
             "lpt9.old", "Con .x", "COM\u00B9", "beach.cr2", "\xFF"})
        expectRefused([&] { return rename(name); }, ErrorCode::InvalidValue);
    expectRefused([&] { return rename(std::string(250, 'x')); }, ErrorCode::InvalidValue);
    EXPECT_TRUE(rename("B\u00E1r 1.2 com1"));
}

TEST_F(FileChanges, OpenSessionMakesThePhotoBusy)
{
    loaded(A);
    auto session = std::make_shared<core::EditSession>(workspace->begin(A, param::exposure, Actor::User).value());
    expectRefused([&] { return move(); }, ErrorCode::Busy);
    session->cancel();

    ASSERT_TRUE(core::startMoving(*workspace, {A}, testPath("D:/other")));
    startFilesMoving();
    EXPECT_EQ(workspace->begin(A, param::exposure, Actor::User).error().code, ErrorCode::Busy);
    Outcome late;
    setExposure(A, 2.0f, late.done());
    settle();
    EXPECT_EQ(late.error(), ErrorCode::NotFound);
    EXPECT_NE(late.result->error().message.find("other"), std::string::npos);
    EXPECT_TRUE(files->files.contains(NEW.path));
}

TEST_F(FileChanges, WaitingEditsAreSavedFirst)
{
    setExposure(A, 1.0f);
    ASSERT_TRUE(move());
    EXPECT_EQ(loaded(NEW).state()->tone.exposure, 1.0f);
    waitForSave();
    EXPECT_FALSE(files->files.contains(editOf(A)));
}

TEST_F(FileChanges, WhenSavingFailsThePhotoStays)
{
    setExposure(A, 1.0f);
    settle();
    files->disk_full = true;
    expectRefused([&] { return move(); }, ErrorCode::IoFailure);
    files->disk_full = false;
    now += 10s;
    settle();
    EXPECT_TRUE(files->files.contains(editOf(A))) << "it is tried again as usual";
    EXPECT_TRUE(workspace->begin(A, param::exposure, Actor::User));
}

TEST_F(FileChanges, ClosingFinishesAMoveThatHasStarted)
{
    addEdit();
    ASSERT_TRUE(core::startMoving(*workspace, {A, B}, testPath("D:/other")));
    startFilesMoving();
    workspace->close();
    workspace->runPending();
    EXPECT_FALSE(workspace->isClosed());
    settle();
    EXPECT_TRUE(workspace->isClosed());
    EXPECT_TRUE(files->files.contains(NEW.path));
    EXPECT_TRUE(files->files.contains(B.path));
}

TEST_F(FileChanges, FallbackEditMovesToThePhoto)
{
    files->read_only_folders.insert(testPath("D:/photos"));
    setExposure(A, 1.0f);
    waitForSave();
    ASSERT_FALSE(files->files.contains(editOf(A)));
    files->read_only_folders.clear();
    ASSERT_TRUE(move());
    EXPECT_TRUE(files->files.contains(editOf(NEW)));
    EXPECT_TRUE(std::ranges::none_of(files->files, [](const auto & file) { return file.first.parent_path() == FALLBACK; }));
}

TEST_F(FileChanges, TheTidiedJpegFollows)
{
    const fs::path tidied = testPath("D:/photos/JPEG/a.JPG");
    const auto expectAt = [&](const fs::path & jpeg) {
        const auto found = std::ranges::find_if(files->files, [](const auto & file) { return core::isJpegName(file.first); });
        ASSERT_NE(found, files->files.end());
        EXPECT_EQ(found->first, jpeg);
    };
    addJpeg(tidied);
    ASSERT_TRUE(rename("beach"));
    expectAt(testPath("D:/photos/JPEG/beach.JPG"));
    addPhoto(A, source->photos[A]);
    files->times[A.path] = 0;
    files->files.erase(testPath("D:/photos/JPEG/beach.JPG"));

    addJpeg(tidied);
    ASSERT_TRUE(move());
    expectAt(testPath("D:/other/JPEG/a.JPG"));
    EXPECT_TRUE(files->folders.contains(testPath("D:/other/JPEG")));
    files->files.erase(testPath("D:/other/JPEG/a.JPG"));
    files->files.erase(NEW.path);

    addPhoto(A, source->photos[A]);
    addJpeg(tidied);
    ASSERT_TRUE(move(testPath("D:/photos/JPEG")));
    expectAt(tidied);
    files->files.erase(testPath("D:/photos/JPEG/a.CR2"));

    addPhoto(A, source->photos[A]);
    files->not_recyclable.insert(tidied);
    expectRefusedNow([&] { return recycle(); }, ErrorCode::Unsupported);
    files->not_recyclable.clear();
    ASSERT_TRUE(recycle());
    EXPECT_TRUE(files->recycled.contains(tidied));
}

TEST_F(FileChanges, ADoubtfulTidiedJpegStays)
{
    const fs::path tidied = testPath("D:/photos/JPEG/a.JPG");
    addJpeg(tidied);
    const auto left = [&](const fs::path & extra) {
        files->files[extra] = "x";
        const auto names = files->fileNames(testPath("D:/photos")).value();
        core::JpegPairs pairs(files, source, services().exports);
        const auto found = pairs.findWithTidied(A, names).value();
        files->files.erase(extra);
        return found.back().doubt;
    };
    EXPECT_EQ(left(testPath("D:/photos/b.txt")), std::nullopt);
    EXPECT_EQ(left(testPath("D:/photos/a.jpg")), PairDoubt::SeveralJpegs);
    EXPECT_EQ(left(testPath("D:/photos/JPEG/a.CR2")), PairDoubt::SeveralPhotos);
    EXPECT_EQ(left(testPath("D:/photos/JPEG/a.JPG.xmp")), PairDoubt::HasOwnFiles);
    EXPECT_EQ(left(testPath("D:/photos/JPEG/a.xmp")), PairDoubt::HasOwnFiles);

    source->jpegs[tidied].software = "PixelLight";
    const auto moved = move();
    ASSERT_TRUE(moved);
    ASSERT_EQ(moved->left.size(), 1u);
    EXPECT_EQ(moved->left[0].file, tidied);
    EXPECT_FALSE(moved->left[0].failed);
    EXPECT_TRUE(files->files.contains(tidied));
}

TEST_F(FileChanges, PhotosInTheJpegFolderKeepTheirOwnJpeg)
{
    const model::PhotoId inside{testPath("D:/photos/JPEG/a.CR2")};
    const fs::path jpeg = testPath("D:/photos/JPEG/a.JPG");
    addPhoto(inside, source->photos[A]);
    addJpeg(jpeg);
    core::JpegPairs pairs(files, source, services().exports);
    const auto doubt = [&] {
        return pairs.findWithTidied(inside, files->fileNames(testPath("D:/photos/JPEG")).value()).value().at(0).doubt;
    };
    EXPECT_EQ(doubt(), PairDoubt::SeveralPhotos);
    files->files.erase(A.path);
    EXPECT_EQ(doubt(), std::nullopt);
}

TEST_F(FileChanges, APhotoThatCannotBeReadMovesWithItsEdit)
{
    source->photos.clear();
    for (const std::string text : {"{\"format_version\": 1, \"cut off", "{\"format_version\": 99}"})
    {
        files->files[editOf(A)] = text;
        files->files[testPath("D:/photos/a.CR2.pixellight.json.corrupt")] = "older";
        const auto moved = move();
        ASSERT_TRUE(moved) << moved.error().message;
        EXPECT_TRUE(moved->isComplete());
        EXPECT_EQ(files->files[editOf(NEW)], text);
        EXPECT_TRUE(files->files.contains(testPath("D:/other/a.CR2.pixellight.json.corrupt")));
        EXPECT_FALSE(files->files.contains(A.path) || files->files.contains(editOf(A)));
        files->files[A.path] = files->files[NEW.path];
        std::erase_if(files->files, [](const auto & file) { return file.first.parent_path() == testPath("D:/other"); });
    }
    files->files[editOf(A)] = "x";
    ASSERT_TRUE(rename("beach"));
    EXPECT_EQ(files->files[editOf(RENAMED)], "x");
    files->files[A.path] = "raw";
    files->files[editOf(A)] = "x";
    ASSERT_TRUE(recycle());
    EXPECT_TRUE(files->recycled.contains(A.path) && files->recycled.contains(editOf(A)));
    EXPECT_EQ(source->reads[A], 0);
}

TEST_F(FileChanges, AnUnreadablePhotoGetsNoEditOfAnotherOne)
{
    files->read_only_folders.insert(testPath("D:/photos"));
    setExposure(A, 1.0f);
    waitForSave();
    files->read_only_folders.clear();
    const auto edit = std::ranges::find_if(files->files, [](const auto & file) { return file.first.parent_path() == FALLBACK; })->first;
    const std::string of_first = files->files[edit], first = files->files[A.path];
    source->photos.clear();
    start();
    for (const std::string text : {of_first, std::string("{")})
    {
        files->files[A.path] = "another photo in the same place";
        files->files[edit] = text;
        const auto moved = move();
        ASSERT_TRUE(moved) << moved.error().message;
        EXPECT_FALSE(files->files.contains(editOf(NEW)));
        EXPECT_EQ(files->files[edit], text);
        EXPECT_EQ(moved->isComplete(), text == of_first);
        files->files.erase(NEW.path);
    }
    files->files[A.path] = first;
    files->files[edit] = of_first;
    ASSERT_TRUE(move());
    EXPECT_EQ(files->files[editOf(NEW)], of_first);
    EXPECT_FALSE(files->files.contains(edit));
}

TEST_F(FileChanges, AFileThatCannotBeOpenedStays)
{
    files->unreadable.insert(A.path);
    expectRefused([&] { return move(); }, ErrorCode::IoFailure);
    expectRefused([&] { return recycle(); }, ErrorCode::IoFailure);
}

TEST_F(FileChanges, CommandsAroundAMoveOfAnUnreadablePhoto)
{
    source->photos.erase(A);
    Outcome before, after;
    std::optional<model::Result<MovedFiles>> moved;
    setExposure(A, 1.0f, before.done());
    core::renamePhoto(*workspace, A, "b", [&](model::Result<MovedFiles> result) { moved = std::move(result); });
    setExposure(A, 1.0f, after.done());
    settle();
    EXPECT_EQ(before.calls, 1);
    EXPECT_EQ(after.calls, 1);
    EXPECT_EQ(moved->error().code, ErrorCode::AlreadyExists);

    source->photos[A] = photoInfo();
    core::renamePhoto(*workspace, A, "b", [&](model::Result<MovedFiles> result) { moved = std::move(result); });
    Outcome later;
    setExposure(A, 2.0f, later.done());
    workspace->runPending();
    EXPECT_EQ(workers->waiting.size(), 1u) << "it is not loaded while its files move";
    settle();
    EXPECT_FALSE(*moved);
    EXPECT_TRUE(later.succeeded()) << "it is loaded after the move has failed";
}

TEST_F(FileChanges, GroupUndoReachesAMovedPhoto)
{
    const uint64_t job = core::startChange(*workspace, {A}, Actor::User,
        [](core::Workspace & workspace, model::PhotoId photo, core::Origin origin, core::CommandDone done) {
            core::apply(workspace, photo, {{{param::exposure, 2.0f}}}, param::exposure, origin, std::move(done));
        });
    settle();
    const core::GroupId group = workspace->jobs().find(job)->group;
    ASSERT_TRUE(move());
    ASSERT_TRUE(core::startUndo(*workspace, group));
    settle();
    EXPECT_EQ(loaded(NEW).state()->tone.exposure, 0.0f);
}

TEST_F(FileChanges, SidecarOfTwoRawFilesStays)
{
    files->files[testPath("D:/photos/a.xmp")] = "xmp";
    files->files[testPath("D:/photos/A.nef")] = "raw";
    addJpeg();
    const auto moved = move();
    ASSERT_TRUE(moved);
    EXPECT_TRUE(moved->others.empty());
    EXPECT_EQ(moved->left.size(), 2u);
    EXPECT_TRUE(files->files.contains(testPath("D:/photos/a.xmp")));
    EXPECT_TRUE(files->files.contains(JPEG));
}

TEST_F(FileChanges, RecycleTakesEverythingOrNothing)
{
    addEdit();
    addJpeg();
    files->not_recyclable.insert(JPEG);
    expectRefused([&] { return recycle(); }, ErrorCode::Unsupported);
    files->not_recyclable.clear();
    ASSERT_TRUE(recycle());
    EXPECT_EQ(files->recycled.size(), 3u);
    EXPECT_EQ(count(EventType::PhotoRemoved), 1);
    EXPECT_EQ(workspace->find(A), nullptr);
}

TEST_F(FileChanges, EveryReasonForADoubtfulPair)
{
    addJpeg();
    EXPECT_EQ(doubtOfA(), std::nullopt);
    const auto with = [&](const fs::path & extra) {
        files->files[extra] = "x";
        const auto doubt = doubtOfA();
        files->files.erase(extra);
        return doubt;
    };
    EXPECT_EQ(with(testPath("D:/photos/A.rw2")), PairDoubt::SeveralPhotos);
    EXPECT_EQ(with(testPath("D:/photos/A.jpeg")), PairDoubt::SeveralJpegs);
    EXPECT_EQ(with(testPath("D:/photos/a.jpg.xmp")), PairDoubt::HasOwnFiles);
    files->times[JPEG] = files->times[A.path] + 60 * SECOND;
    EXPECT_EQ(doubtOfA(), PairDoubt::OtherFileTime);
    files->times[JPEG] = files->times[A.path] + 3 * SECOND;
    EXPECT_EQ(doubtOfA(), std::nullopt);

    std::ostringstream exported;
    exported << R"({"files": [{"path": )" << fs::path(testPath("D:/photos/a.JPG")).make_preferred() << R"(, "size": 1, "time": 2}]})";
    files->files[EXPORT_LIST] = exported.str();
    EXPECT_EQ(doubtOfA(), PairDoubt::Exported);
    files->files[EXPORT_LIST] = "{";
    EXPECT_EQ(doubtOfA(), PairDoubt::ExportsUnknown);
    files->files.erase(EXPORT_LIST);

    model::JpegInfo & info = source->jpegs[JPEG];
    const model::JpegInfo good = info;
    info.software = "PixelLight";
    EXPECT_EQ(doubtOfA(), PairDoubt::Exported);
    info.software = "Digital Photo Professional";
    EXPECT_EQ(doubtOfA(), PairDoubt::OtherProgram);
    info.software = "Ver.1.02";
    EXPECT_EQ(doubtOfA(), std::nullopt);
    info = good;
    info.metadata.capture_time.reset();
    EXPECT_EQ(doubtOfA(), PairDoubt::NoCaptureData);
    info.metadata.capture_time = {NOON.local + 1s};
    EXPECT_EQ(doubtOfA(), PairDoubt::OtherCaptureTime);
    info = good;
    info.metadata.model = "Canon EOS R5";
    EXPECT_EQ(doubtOfA(), PairDoubt::OtherCamera);
    source->jpegs.clear();
    EXPECT_EQ(doubtOfA(), PairDoubt::JpegUnreadable);
    source->jpegs[JPEG] = good;
    source->photos.erase(A);
    EXPECT_EQ(doubtOfA(), PairDoubt::PhotoUnreadable);
}

TEST_F(FileChanges, JpegsAreListedAndCheckedAgainBeforeTheyMove)
{
    addJpeg();
    files->files[testPath("D:/photos/2020/b.jpg")] = files->files[testPath("D:/photos/2020/b.CR2")] = "x";
    std::optional<core::PairedJpegs> listed;
    core::listPairedJpegs(*workspace, testPath("D:/photos"), true, [&](auto result) { listed = std::move(*result); });
    settle();
    ASSERT_EQ(listed->pairs.size(), 2u);
    EXPECT_FALSE(listed->pairs[0].doubt);
    EXPECT_TRUE(listed->pairs[1].doubt);
    files->files[testPath("D:/photos/2021/c.jpg")] = files->files[testPath("D:/photos/2021/c.CR2")] = "x";
    core::listPairedJpegs(*workspace, std::vector<fs::path>{testPath("D:/photos"), testPath("D:/photos/2021")}, [&](auto result) { listed = std::move(*result); });
    settle();
    ASSERT_EQ(listed->pairs.size(), 2u);
    EXPECT_EQ(listed->pairs[1].jpeg, fs::path(testPath("D:/photos/2021/c.jpg"))) << "nothing below the named folders";

    source->jpegs[JPEG].metadata.model = "changed";
    EXPECT_FALSE(finish(core::startMovingJpegs(*workspace, {JPEG}, "JPEG")));
    EXPECT_TRUE(files->files.contains(JPEG));
    EXPECT_FALSE(core::startMovingJpegs(*workspace, {JPEG}, "../x"));
    addJpeg();
    files->files[testPath("D:/photos/JPEG/a.JPG")] = "older";
    EXPECT_EQ(finish(core::startMovingJpegs(*workspace, {JPEG}, "JPEG")).error().code, ErrorCode::AlreadyExists);
    files->files.erase(testPath("D:/photos/JPEG/a.JPG"));
    const auto moved = finish(core::startMovingJpegs(*workspace, {JPEG}, "JPEG"));
    ASSERT_TRUE(moved) << moved.error().message;
    EXPECT_TRUE(files->files.contains(testPath("D:/photos/JPEG/a.JPG")));
}

class ToAnotherDrive : public FileChanges
{
protected:
    ToAnotherDrive()
    {
        source->photos[THERE] = source->photos[A];
        addEdit();
        addJpeg(TIDIED);
        files->files[testPath("D:/photos/a.xmp")] = "xmp";
        files->times[TIDIED] = files->times[A.path] = 7;
        for (const auto & [from, to] : PLACES)
            originals[from] = files->files[from];
        before = files->files;
    }

    model::Result<MovedFiles> moveThere()
    {
        return move(testPath("E:/other"));
    }

    void expectWhole(bool in_old_place)
    {
        for (const auto & [from, to] : PLACES)
        {
            EXPECT_EQ(files->files.contains(from), in_old_place) << from;
            EXPECT_EQ(files->files[in_old_place ? from : to], originals[from]) << from;
        }
    }

    bool hasTemporaryFiles() const
    {
        return std::ranges::any_of(files->files, [](const auto & file) { return file.first.extension() == ".pixellight-copying"; });
    }

    void again()
    {
        files->files = before;
        files->folders.clear();
        events.clear();
        start();
    }

    const fs::path TIDIED = testPath("D:/photos/JPEG/a.JPG");
    const model::PhotoId THERE{testPath("E:/other/a.CR2")};
    const std::map<fs::path, fs::path> PLACES = {{A.path, THERE.path}, {editOf(A), editOf(THERE)},
        {TIDIED, testPath("E:/other/JPEG/a.JPG")}, {testPath("D:/photos/a.xmp"), testPath("E:/other/a.xmp")}};
    std::map<fs::path, std::string> originals, before;
};

TEST_F(ToAnotherDrive, EverythingGoesAlongAndTheOriginalsAreDeleted)
{
    const auto moved = moveThere();
    ASSERT_TRUE(moved) << moved.error().message;
    EXPECT_TRUE(moved->isComplete());
    EXPECT_FALSE(moved->is_copy);
    EXPECT_EQ(moved->photo, THERE.path);
    EXPECT_EQ(moved->others.size(), 3u);
    expectWhole(false);
    EXPECT_FALSE(hasTemporaryFiles());
    EXPECT_TRUE(files->recycled.empty());
    EXPECT_EQ(files->times[THERE.path], 7);
    EXPECT_EQ(files->times[testPath("E:/other/JPEG/a.JPG")], 7);
    EXPECT_EQ(count(EventType::PhotoMoved), 1);
    EXPECT_EQ(loaded(THERE).state()->tone.exposure, 1.0f);
}

TEST_F(ToAnotherDrive, ACrashOrFailureAtAnyStepLosesNothing)
{
    for (const bool crash : {true, false})
        for (int step = 0;; ++step)
        {
            SCOPED_TRACE(std::format("{} {}", crash ? "crash" : "failure", step));
            again();
            files->changes = 0;
            files->fail_at = step;
            files->fail_from_there = crash;
            const auto moved = moveThere();
            if (files->changes <= step)
            {
                EXPECT_GE(step, 13) << "4 copies, 1 folder, 4 names, 4 originals";
                expectWhole(false);
                break;
            }
            files->fail_at.reset();
            files->fail_from_there = false;
            for (const auto & [from, to] : PLACES)
                EXPECT_TRUE((files->files.contains(from) && files->files[from] == originals[from]) ||
                    (files->files.contains(to) && files->files[to] == originals[from])) << from;
            const bool is_old = files->files.contains(A.path), is_new = files->files.contains(THERE.path);
            EXPECT_TRUE(is_old || is_new);
            if (is_old)
                expectWhole(true);
            if (is_new)
                for (const auto & [from, to] : PLACES)
                    EXPECT_EQ(files->files[to], originals[from]) << to;
            EXPECT_EQ(moved.has_value(), is_new);
            if (moved)
            {
                EXPECT_EQ(moved->is_copy, is_old);
                EXPECT_EQ(moved->isComplete(), !is_old && !files->files.contains(TIDIED) && !files->files.contains(editOf(A)) &&
                    !files->files.contains(testPath("D:/photos/a.xmp")));
            }
            else if (!crash)
                EXPECT_EQ(files->files, before);
            start();
            EXPECT_EQ(loaded(is_new ? THERE : A).state()->tone.exposure, 1.0f);
            if (is_old)
                EXPECT_EQ(loaded(A).state()->tone.exposure, 1.0f);
        }
}

TEST_F(ToAnotherDrive, WhenTheOriginalsCannotBeDeletedBothArePhotos)
{
    const core::Document & document = loaded(A);
    for (const fs::path & file : {A.path, TIDIED})
    {
        files->write_protected = {file};
        const auto copied = moveThere();
        ASSERT_TRUE(copied) << copied.error().message;
        EXPECT_TRUE(copied->is_copy);
        EXPECT_EQ(copied->left.size(), 4u);
        EXPECT_EQ(copied->left[0].file, A.path);
        expectWhole(true);
        for (const auto & [from, to] : PLACES)
            EXPECT_EQ(files->files[to], originals[from]) << to;
        EXPECT_EQ(count(EventType::PhotoMoved), 0);
        EXPECT_EQ(workspace->find(A), &document);
        std::erase_if(files->files, [](const auto & other) { return testDrive(other.first) == "E:"; });
        files->folders.clear();
    }
    files->write_protected = {A.path};
    ASSERT_TRUE(moveThere());
    setExposure(A, 2.0f);
    waitForSave();
    EXPECT_EQ(loaded(THERE).state()->tone.exposure, 1.0f);
    EXPECT_EQ(loaded(A).state()->tone.exposure, 2.0f);
}

TEST_F(ToAnotherDrive, AFileThatChangesIsNeverDeleted)
{
    files->before_removing = [&] { files->times[TIDIED] = 8; };
    EXPECT_TRUE(moveThere()->is_copy);
    expectWhole(true);
    files->before_removing = [&] { files->files.erase(THERE.path); };
    again();
    EXPECT_TRUE(moveThere()->is_copy);
    expectWhole(true);
    files->before_removing = nullptr;

    again();
    ASSERT_TRUE(core::startMoving(*workspace, {A}, testPath("E:/other")));
    startFilesMoving();
    files->files[TIDIED] = "changed";
    settle();
    EXPECT_TRUE(files->files.contains(A.path));
    EXPECT_FALSE(files->files.contains(THERE.path) || hasTemporaryFiles());

    again();
    ASSERT_TRUE(core::startMoving(*workspace, {A}, testPath("E:/other")));
    startFilesMoving();
    files->files[testPath("D:/photos/a.CR2.xmp")] = "new";
    settle();
    expectWhole(true);
    EXPECT_FALSE(files->files.contains(THERE.path) || hasTemporaryFiles());
}

TEST_F(ToAnotherDrive, NothingHappensWhenACopyIsNotTheSameOrHasNoRoom)
{
    files->bad_copies = true;
    expectRefused([&] { return moveThere(); }, ErrorCode::IoFailure);
    files->bad_copies = false;
    files->free_space = 1000;
    expectRefused([&] { return moveThere(); }, ErrorCode::IoFailure);
    files->free_space = 1 << 30;
    files->unreadable.insert(TIDIED);
    expectRefused([&] { return moveThere(); }, ErrorCode::Busy);
}

TEST_F(ToAnotherDrive, EditingGoesOnUntilTheCopyIsThere)
{
    ASSERT_TRUE(core::startMoving(*workspace, {A}, testPath("E:/other")));
    workspace->runPending();
    ASSERT_EQ(workers->waiting.size(), 1u);
    setExposure(A, 3.0f);
    workspace->runPending();
    EXPECT_EQ(workspace->find(A)->state()->tone.exposure, 3.0f);
    settle();
    EXPECT_EQ(loaded(THERE).state()->tone.exposure, 3.0f);
    EXPECT_FALSE(files->files.contains(A.path) || files->files.contains(editOf(A)));
}

TEST_F(ToAnotherDrive, CancelStopsInTheMiddleOfAPhoto)
{
    const uint64_t job = core::startMoving(*workspace, {A, B}, testPath("E:/other")).value();
    for (const bool is_copied : {false, true})
    {
        const uint64_t number = is_copied ? core::startMoving(*workspace, {A}, testPath("E:/other")).value() : job;
        workspace->runPending();
        ASSERT_EQ(workers->waiting.size(), 1u);
        if (is_copied)
            workers->runOne();
        ASSERT_TRUE(workspace->jobs().cancel(number));
        settle();
        const core::Job & ended = *workspace->jobs().find(number);
        ASSERT_TRUE(ended.isFinished());
        EXPECT_EQ(ended.items[0].result->error().code, ErrorCode::Cancelled);
        EXPECT_EQ(files->files, before);
    }
    auto session = std::make_shared<core::EditSession>(workspace->begin(A, param::exposure, Actor::User).value());
    expectRefused([&] { return moveThere(); }, ErrorCode::Busy);
    session->cancel();
}

TEST_F(ToAnotherDrive, OldTemporaryFilesAreRemovedOnlyWhenTheirContentIsSafe)
{
    const fs::path part = testPath("E:/other/a.CR2.12345678-1.pixellight-copying"), other = testPath("E:/other/a.CR2.12345678-2.pixellight-copying"),
        of_another = testPath("E:/other/b.CR2.12345678-3.pixellight-copying");
    files->files[part] = originals[A.path].substr(0, 5);
    files->files[other] = "something else";
    files->files[of_another] = "x";
    const auto moved = moveThere();
    ASSERT_TRUE(moved);
    EXPECT_TRUE(moved->isComplete());
    ASSERT_EQ(moved->left.size(), 1u);
    EXPECT_EQ(moved->left[0].file, other);
    EXPECT_FALSE(files->files.contains(part));
    EXPECT_TRUE(files->files.contains(other) && files->files.contains(of_another));
}

TEST_F(ToAnotherDrive, OnARealDisk)
{
    class TwoDrives : public core::DiskFileSystem
    {
    public:
        model::Result<bool> isSameDrive(const fs::path &, const fs::path &) override { return false; }
    };
    const fs::path folder = fs::canonical(fs::temp_directory_path()) / std::format("pixellight_two_drives_{}",
        std::chrono::steady_clock::now().time_since_epoch().count());
    const fs::perms writing = fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write;
    fs::create_directories(folder / "card" / "JPEG");
    fs::create_directories(folder / "other");
    const std::string large(3'000'000, 'x');
    for (const char * name : {"a.CR2", "b.CR2", "c.CR2"})
        std::ofstream(folder / "card" / name, std::ios::binary) << large << name;
    std::ofstream(folder / "card" / "a.CR2.pixellight.json") << "damaged";
    std::ofstream(folder / "card" / "empty.CR2");
    const auto old = fs::file_time_type::clock::now() - 1000h;
    fs::last_write_time(folder / "card" / "a.CR2", old);
    const auto written = fs::last_write_time(folder / "card" / "a.CR2");
    fs::permissions(folder / "card" / "c.CR2", writing, fs::perm_options::remove);
    core::Services parts = services();
    parts.disk = std::make_shared<TwoDrives>();
    parts.files = std::make_shared<core::EditFiles>(parts.disk, folder / "data");
    parts.exports = std::make_shared<core::ExportFiles>(parts.disk, folder / "data" / "exports.json");
    {
        core::Workspace real(std::move(parts));
        std::ifstream reader(folder / "card" / "b.CR2");
        const uint64_t number = core::startMoving(real, {{folder / "card" / "a.CR2"}, {folder / "card" / "b.CR2"},
            {folder / "card" / "c.CR2"}, {folder / "card" / "empty.CR2"}}, folder / "other").value();
        for (real.runPending(); !workers->waiting.empty(); real.runPending())
            workers->runOne();
        const core::Job & job = *real.jobs().find(number);
        for (const core::JobItem & item : job.items)
            ASSERT_TRUE(*item.result) << item.result->error().message;
        EXPECT_FALSE((*job.items[0].result)->moved.is_copy);
#ifdef _WIN32
        EXPECT_TRUE((*job.items[1].result)->moved.is_copy) << "another program reads it";
#endif
        EXPECT_TRUE((*job.items[2].result)->moved.is_copy) << "it is write-protected";
        EXPECT_FALSE((*job.items[3].result)->moved.is_copy);
    }
    EXPECT_FALSE(fs::exists(folder / "card" / "a.CR2") || fs::exists(folder / "card" / "a.CR2.pixellight.json"));
    EXPECT_TRUE(fs::exists(folder / "card" / "c.CR2"));
    EXPECT_EQ(fs::last_write_time(folder / "other" / "a.CR2"), written);
    EXPECT_EQ(fs::file_size(folder / "other" / "a.CR2"), large.size() + 5);
    EXPECT_EQ(std::distance(fs::directory_iterator(folder / "other"), {}), 5);
    fs::permissions(folder / "card" / "c.CR2", writing, fs::perm_options::add);
    fs::remove_all(folder);
}

TEST_F(FileChanges, OnARealDisk)
{
    const fs::path folder = fs::canonical(fs::temp_directory_path()) / std::format("pixellight_file_changes_{}",
        std::chrono::steady_clock::now().time_since_epoch().count());
    fs::create_directories(folder / "photos" / "other");
    const model::PhotoId photo{folder / "photos" / fs::path(u8"k\u00E9p.CR2")};
    const fs::path jpeg = fs::path(photo.path).replace_extension(".jpg");
    std::ofstream(photo.path) << "raw";
    std::ofstream(jpeg) << "jpeg";
    std::ofstream(photo.path.native() + fs::path(".xmp").native()) << "xmp";
    const auto disk = std::make_shared<core::DiskFileSystem>();
    const model::PhotoId moved{folder / "photos" / "other" / photo.path.filename()}, renamed{folder / "photos" / "other" / "x.CR2"};
    for (const model::PhotoId & id : {photo, moved, renamed})
        source->photos[id] = source->photos[A];
    source->jpegs[jpeg].metadata = source->jpegs[moved.path.parent_path() / jpeg.filename()].metadata =
        source->photos[A].metadata;
    core::Services parts = services();
    parts.disk = disk;
    parts.files = std::make_shared<core::EditFiles>(disk, folder / "data");
    parts.exports = std::make_shared<core::ExportFiles>(disk, folder / "data" / "exports.json");
    {
        core::Workspace real(std::move(parts));
        const auto settle_real = [&] {
            real.runPending();
            for (; !workers->waiting.empty(); real.runPending())
                workers->runOne();
        };
        const auto job = [&](const fs::path & to, const model::PhotoId & id) {
            const uint64_t number = core::startMoving(real, {id}, to).value();
            settle_real();
            return real.jobs().find(number)->items[0].result.value();
        };
        core::apply(real, photo, {{{param::exposure, 1.0f}}}, param::exposure, Actor::User, nullptr);
        EXPECT_EQ(job(folder / "photos" / "missing", photo).error().code, ErrorCode::NotFound);
        EXPECT_EQ(job(folder / "photos", photo).error().code, ErrorCode::AlreadyExists);
        const auto result = job(folder / "photos" / "other", photo);
        ASSERT_TRUE(result) << result.error().message;
        EXPECT_EQ(result->moved.others.size(), 3u);
        EXPECT_TRUE(result->moved.left.empty());
        EXPECT_EQ(std::distance(fs::directory_iterator(folder / "photos"), {}), 1);
        std::optional<model::Result<MovedFiles>> last;
        core::renamePhoto(real, moved, "x", [&](auto result) { last = std::move(result); });
        settle_real();
        ASSERT_TRUE(*last) << last->error().message;
        std::set<fs::path> names;
        for (const auto & entry : fs::directory_iterator(folder / "photos" / "other"))
            names.insert(entry.path().filename());
        EXPECT_EQ(names, (std::set<fs::path>{"x.CR2", "x.CR2.pixellight.json", "x.CR2.xmp", "x.jpg"}));
        core::load(real, renamed, nullptr);
        settle_real();
        EXPECT_EQ(real.find(renamed)->state()->tone.exposure, 1.0f);
    }
    fs::remove_all(folder);
}

TEST_F(FileChanges, AJpegInAFolderNamedJpgGoesWithItsPhotoAndANewFolderIsNamedJPEG)
{
    const fs::path tidied = testPath("D:/photos/jpg/a.JPG");
    addJpeg(tidied);
    const auto moved = move();
    ASSERT_TRUE(moved) << moved.error().message;
    EXPECT_FALSE(files->files.contains(tidied));
    EXPECT_TRUE(files->files.contains(testPath("D:/other/JPEG/a.JPG")));
    files->files[testPath("D:/photos/jpg/x.JPG")] = files->files[testPath("D:/photos/jpeg/x.JPG")] = "";
    EXPECT_EQ(core::findJpegSubfolder(*files, testPath("D:/photos")), fs::path(testPath("D:/photos/jpeg")));
}
