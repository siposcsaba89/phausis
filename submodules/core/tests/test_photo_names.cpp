#include <core/file_changes.h>
#include <core/photo_changes.h>
#include <core/photo_names.h>
#include "workspace_support.h"

namespace
{
using core::NamePattern;
using core::NameProblem;
using core::NumberPart;
using Names = std::vector<std::string>;

const std::chrono::local_seconds NOON = std::chrono::local_days(std::chrono::year(2020) / 8 / 1) + 12h;

model::PhotoId photo(const std::string & name)
{
    const std::string path = testPath("D:/photos/") + name;
    return {std::u8string(path.begin(), path.end())};
}

class PhotoNames : public WorkspaceTest
{
protected:
    void add(const std::string & name, std::optional<std::chrono::local_seconds> time = NOON)
    {
        model::PhotoInfo info = photoInfo();
        if (time)
            info.metadata.capture_time = {*time};
        addPhoto(photo(name), info);
        group.push_back({photo(name)});
    }

    std::vector<core::PlannedName> plan(const NamePattern & pattern)
    {
        std::optional<core::NameFacts> facts;
        core::readNameFacts(*workspace, group, true, nullptr, nullptr,
            [&](model::Result<core::NameFacts> read) { facts = std::move(*read); });
        settle();
        return core::planNames(*facts, pattern).value();
    }

    static Names namesOf(const std::vector<core::PlannedName> & plan)
    {
        Names names;
        for (const core::PlannedName & name : plan)
            names.push_back(name.problem == NameProblem::None ? core::toUtf8(name.new_photo.path.stem()) : "-");
        return names;
    }

    Names preview(const NamePattern & pattern)
    {
        return namesOf(plan(pattern));
    }

    const core::Job & run(uint64_t number)
    {
        settle();
        return *workspace->jobs().find(number);
    }

    core::GroupId rename(const NamePattern & pattern)
    {
        const auto names = plan(pattern);
        return run(core::startRenaming(*workspace, names).value()).group;
    }

    std::map<fs::path, std::string> filesNow()
    {
        auto now = files->files;
        std::erase_if(now, [](const auto & file) { return file.first.extension() == ".json"; });
        return now;
    }

    std::vector<core::PhotoToName> group;
};

const NamePattern COUNTER{.has_date = false, .number = NumberPart::Counter};
}

TEST_F(PhotoNames, PartsThatAreMissingLeaveNoGap)
{
    add("IMG_0784.CR2", NOON);
    EXPECT_EQ(preview({.place = "Pécs, vár"}), Names{"2020-08-01_Pécs, vár_0784"});
    EXPECT_EQ(preview({.place = "  "}), Names{"2020-08-01_0784"});
    EXPECT_EQ(preview({.place = " Őrség ", .number = NumberPart::None}), Names{"2020-08-01_Őrség"});
    EXPECT_EQ(preview({.has_date = false}), Names{"0784"});
    EXPECT_FALSE(core::planNames({}, {.has_date = false, .place = " ", .number = NumberPart::None}));
    for (const char * place : {"a/b", "a:b", "a\nb"})
        EXPECT_EQ(preview({.place = place}), Names{"-"}) << place;
    for (const char * place : {"con", "St."})
        EXPECT_EQ(preview({.has_date = false, .place = place, .number = NumberPart::None}), Names{"-"}) << place;
    EXPECT_EQ(preview({.place = std::string(250, 'a')}), Names{"-"});
}

TEST_F(PhotoNames, PhotosWithoutTimeOrNumberKeepTheirNames)
{
    add("a1.CR2");
    add("b2.CR2", std::nullopt);
    add("c.CR2");
    group.push_back({photo("gone3.CR2")});
    add("d4.CR2");
    source->photos.erase(photo("d4.CR2"));
    const auto names = plan({});
    std::vector<NameProblem> problems;
    for (const core::PlannedName & name : names)
        problems.push_back(name.problem);
    EXPECT_EQ(problems, (std::vector{NameProblem::None, NameProblem::NoCaptureTime, NameProblem::NoNumber,
        NameProblem::NotFound, NameProblem::Unreadable}));
    const core::Job & job = run(core::startRenaming(*workspace, names).value());
    EXPECT_TRUE(*job.items[0].result);
    EXPECT_FALSE(*job.items[1].result);
    EXPECT_TRUE(files->files.contains(photo("b2.CR2").path));
    EXPECT_EQ(preview({.has_date = false, .number = NumberPart::Counter, .first_number = 9}), (Names{"-", "09", "10", "-", "11"}));
}

TEST_F(PhotoNames, TakenNamesGetANumberAndKeepItLater)
{
    add("IMG_7784.CR2");
    add("DSC7784.ARW");
    add("P7784.CR2");
    files->files[testPath("D:/photos/2020-08-01_7784 (2).mp4")] = "";
    EXPECT_EQ(preview({}), (Names{"2020-08-01_7784", "2020-08-01_7784 (3)", "2020-08-01_7784 (4)"}));
    rename({});
    group = {{photo("2020-08-01_7784 (4).CR2"), NOON}, {photo("2020-08-01_7784 (3).ARW"), NOON},
        {photo("2020-08-01_7784.CR2"), NOON}};
    for (const core::PlannedName & name : plan({}))
        EXPECT_FALSE(name.isChange() || name.problem != NameProblem::None);
    EXPECT_EQ(preview({.place = "Pécs"}), (Names{"2020-08-01_Pécs_7784", "2020-08-01_Pécs_7784 (2)", "2020-08-01_Pécs_7784 (3)"}));
}

TEST_F(PhotoNames, NamesCanBeSwappedAndChangeOnlyTheirCase)
{
    add("2.CR2");
    add("3.CR2");
    add("1.CR2");
    add("5.CR2");
    add("4.CR2");
    files->files[testPath("D:/photos/3.xmp")] = "of 3";
    setExposure(photo("2.CR2"), 1.0f);
    waitForSave();
    const auto before = filesNow();
    const core::GroupId names = rename(COUNTER);
    for (const auto & [from, to] : std::map<std::string, std::string>{{"2", "1"}, {"3", "2"}, {"1", "3"}, {"5", "4"}, {"4", "5"}})
        EXPECT_EQ(files->files[photo(to + ".CR2").path], before.at(photo(from + ".CR2").path));
    EXPECT_EQ(files->files[testPath("D:/photos/2.xmp")], "of 3");
    EXPECT_EQ(loaded(photo("1.CR2")).state()->tone.exposure, 1.0f);
    EXPECT_EQ(filesNow().size(), before.size());

    run(core::startUndo(*workspace, names).value());
    EXPECT_EQ(filesNow(), before);
    EXPECT_EQ(loaded(photo("2.CR2")).state()->tone.exposure, 1.0f);
    run(core::startRedo(*workspace, names).value());
    EXPECT_EQ(files->files[testPath("D:/photos/2.xmp")], "of 3");

    group.clear();
    add("őrség_7.CR2");
    const auto job = run(core::startRenaming(*workspace, plan({.has_date = false, .place = "Őrség"})).value());
    EXPECT_TRUE(*job.items[0].result) << job.items[0].result->error().message;
    EXPECT_TRUE(files->files.contains(photo("Őrség_7.CR2").path));
    EXPECT_FALSE(files->files.contains(photo("őrség_7.CR2").path));
}

TEST_F(PhotoNames, EditsOfPhotosRenamedByOthersGoAlong)
{
    for (const char * name : {"a1.CR2", "a2.CR2", "a3.CR2"})
        add(name);
    setExposure(photo("a2.CR2"), 1.0f);
    setExposure(photo("a3.CR2"), 2.0f);
    waitForSave();
    start();
    const std::string second = files->files.at(photo("a2.CR2.pixellight.json").path);
    const std::string third = files->files.at(photo("a3.CR2.pixellight.json").path);
    for (const char * name : {"2.CR2", "3.CR2"})
    {
        auto file = files->files.extract(photo(std::string("a") + name).path);
        add(std::string("b") + name);
        files->files[photo(std::string("b") + name).path] = file.mapped();
    }
    group.erase(group.begin() + 1, group.begin() + 3);
    rename({.place = "x"});
    EXPECT_EQ(files->files[photo("2020-08-01_x_2.CR2.pixellight.json").path], second);
    EXPECT_EQ(files->files[photo("2020-08-01_x_3.CR2.pixellight.json").path], third);
    EXPECT_FALSE(files->files.contains(photo("a2.CR2.pixellight.json").path));
}

TEST_F(PhotoNames, AFailureAtAnyStepLosesNothingAndTheOthersGoOn)
{
    for (int step = 0; step < 12; ++step)
    {
        SCOPED_TRACE(step);
        group.clear();
        files->files.clear();
        for (const char * name : {"2.CR2", "1.CR2", "b7.CR2", "c8.CR2"})
            add(name);
        start();
        std::set<std::string> content;
        for (const auto & [file, text] : files->files)
            content.insert(text);
        const auto names = plan(COUNTER);
        files->changes = 0;
        files->fail_at = step;
        const core::Job & job = run(core::startRenaming(*workspace, names).value());
        files->fail_at.reset();
        std::set<std::string> now;
        for (const auto & [file, text] : files->files)
        {
            now.insert(text);
            EXPECT_FALSE(core::toUtf8(file).contains("~"));
        }
        EXPECT_EQ(now, content);
        EXPECT_TRUE(job.isFinished());
        EXPECT_TRUE(files->files.contains(photo("4.CR2").path) || files->files.contains(photo("3.CR2").path));
    }
}

TEST_F(PhotoNames, EditsFollowAPhotoThatKeepsTheNameInBetween)
{
    int kept = 0;
    for (int step = 0; step < 10; ++step)
    {
        SCOPED_TRACE(step);
        group.clear();
        files->files.clear();
        add("őrség_7.CR2");
        start();
        setExposure(group[0].photo, 1.0f);
        waitForSave();
        const auto names = plan({.has_date = false, .place = "Őrség"});
        files->changes = 0;
        files->fail_at = step;
        files->fail_from_there = true;
        const auto result = *run(core::startRenaming(*workspace, names).value()).items[0].result;
        files->fail_at.reset();
        const model::PhotoId now{result ? result->file : group[0].photo.path};
        ASSERT_TRUE(files->files.contains(now.path)) << "the job tells where the photo is";
        if (!core::toUtf8(now.path).contains("~"))
            continue;
        ++kept;
        EXPECT_TRUE(result->moved.has_other_name);
        ASSERT_EQ(count(EventType::PhotoMoved), kept);
        EXPECT_EQ(std::ranges::find(events, EventType::PhotoMoved, &core::Event::type)->new_photo, now);
        source->photos[now] = photoInfo();
        EXPECT_EQ(loaded(now).state()->tone.exposure, 1.0f);
    }
    EXPECT_GT(kept, 0);
}

TEST_F(PhotoNames, CancelAndClosingLeaveNoPhotoBetweenTwoNames)
{
    for (const char * name : {"2.CR2", "1.CR2", "4.CR2", "3.CR2"})
        add(name);
    const auto names = plan(COUNTER);
    const uint64_t number = core::startRenaming(*workspace, names).value();
    workspace->runPending();
    workers->runOne();
    workspace->close();
    settle();
    EXPECT_TRUE(workspace->isClosed());
    EXPECT_EQ(files->files[photo("1.CR2").path], "pixels of " + testPath("D:/photos/2.CR2"));
    EXPECT_EQ(files->files[photo("2.CR2").path], "pixels of " + testPath("D:/photos/1.CR2"));
    EXPECT_EQ(files->files[photo("4.CR2").path], "pixels of " + testPath("D:/photos/4.CR2"));
    EXPECT_EQ(workspace->jobs().find(number)->items[2].result->error().code, ErrorCode::Cancelled);
}

TEST_F(PhotoNames, RenamingOnePhotoCanBeUndoneAsAGroup)
{
    add("one.CR2");
    files->files[testPath("D:/photos/one.xmp")] = "of one";
    setExposure(photo("one.CR2"), 1.0f);
    waitForSave();
    const auto before = filesNow();
    const auto rename_one = [&](const char * from, const char * to) {
        std::optional<model::Result<core::MovedFiles>> moved;
        core::renamePhoto(*workspace, photo(from), to, [&](auto result) { moved = std::move(result); });
        settle();
        return moved->value().group;
    };
    const auto undo = [&](core::GroupId group) { return *run(core::startUndo(*workspace, group).value()).items[0].result; };
    const core::GroupId first = rename_one("one.CR2", "two"), second = rename_one("two.CR2", "three");
    EXPECT_FALSE(undo(first)->changed) << "it has another name since";
    EXPECT_TRUE(undo(second)->changed);
    EXPECT_TRUE(undo(first)->changed);
    EXPECT_EQ(filesNow(), before);
    EXPECT_EQ(loaded(photo("one.CR2")).state()->tone.exposure, 1.0f);
    EXPECT_TRUE(run(core::startRedo(*workspace, first).value()).items[0].result->value().changed);
    EXPECT_EQ(files->files[testPath("D:/photos/two.xmp")], "of one");

    files->files[testPath("D:/photos/one.CR2")] = "new";
    EXPECT_EQ(undo(first).error().code, ErrorCode::AlreadyExists);
    files->files.erase(testPath("D:/photos/one.CR2"));
    files->files[testPath("D:/photos/two.CR2")] = "another photo";
    EXPECT_FALSE(undo(first)->changed);
}

TEST_F(PhotoNames, UndoLeavesPhotosThatWereChangedSince)
{
    for (const char * name : {"a1.CR2", "a2.CR2", "a3.CR2", "a4.CR2"})
        add(name);
    const core::GroupId names = rename({.place = "x"});
    core::renamePhoto(*workspace, photo("2020-08-01_x_1.CR2"), "other", nullptr);
    settle();
    files->files[testPath("D:/photos/a2.CR2")] = "new";
    files->files[photo("2020-08-01_x_3.CR2").path] = "another photo";
    const core::Job & job = run(core::startUndo(*workspace, names).value());
    EXPECT_FALSE(job.items[0].result->value().changed);
    EXPECT_EQ(job.items[1].result->error().code, ErrorCode::AlreadyExists);
    EXPECT_FALSE(job.items[2].result->value().changed);
    EXPECT_TRUE(files->files.contains(photo("a4.CR2").path));
    EXPECT_EQ(files->files[testPath("D:/photos/a2.CR2")], "new");
    EXPECT_TRUE(files->files.contains(photo("2020-08-01_x_2.CR2").path));
}
