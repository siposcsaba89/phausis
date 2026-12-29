#include <format>
#include <fstream>
#include <thread>
#include <core/import_folders.h>
#include <core/import_list.h>
#include <core/local_time.h>
#include <core/photo_import.h>
#include "workspace_support.h"
#if defined(__linux__) && !defined(__ANDROID__)
#include "../src/import_places_linux.h"
#endif

namespace
{
using core::FileAmount;
using core::ImportedFile;
using core::ImportOrigin;
using core::PairChoice;
using std::chrono::local_seconds;

const std::chrono::year_month_day DAY = std::chrono::year(2020) / 8 / 1;
const local_seconds NOON = std::chrono::local_days(DAY) + 12h;
const fs::path CARD = testPath("E:/"), PHOTOS = testPath("D:/pictures"), DCIM = testPath("E:/DCIM/100CANON"), DAY_FOLDER = testPath("D:/pictures/2020/2020_08_01");

/// Gives the files of the card as a camera does: without another way to look at them.
class Camera : public core::ImportSource
{
public:
    explicit Camera(std::shared_ptr<FakeFiles> files) : m_card(core::openFolderSource(std::move(files), nullptr, CARD)) {}

    model::Result<std::vector<fs::path>> list(const std::function<bool(core::SourceFile)> & on_file) override
    {
        return m_card->list(on_file);
    }
    model::Result<void> read(const core::SourceFile & file, const core::DataSink & sink) override
    {
        while (hangs)
            std::this_thread::sleep_for(5ms);
        return m_card->read(file, sink);
    }
    void cancel() override {}

    std::atomic<bool> hangs = false;
private:
    std::shared_ptr<ImportSource> m_card;
};

class Import : public WorkspaceTest
{
protected:
    Import()
    {
        source->metadata_of = [this](const fs::path & file) -> std::optional<model::Metadata> {
            const auto text = files->read(file, 100);
            if (!text || !text->starts_with("photo "))
                return std::nullopt;
            model::Metadata data;
            data.model = "Canon EOS 77D";
            data.capture_time = {local_seconds(std::chrono::seconds(std::stoll(text->substr(6))))};
            return data;
        };
        files->files.clear();
    }

    std::string add(const fs::path & file, const std::string & content = "", local_seconds time = NOON)
    {
        const std::string text = std::format("photo {} {} {}", time.time_since_epoch().count(), file.extension().string(), content);
        files->files[file] = text;
        files->times[file] = time.time_since_epoch().count();
        return text;
    }

    void addPair(const std::string & name, const std::string & content = "", local_seconds time = NOON)
    {
        add(DCIM / (name + ".CR2"), content, time);
        add(DCIM / (name + ".JPG"), content, time);
    }

    model::Result<core::ImportList> list(core::ImportTarget target = {PHOTOS})
    {
        std::optional<model::Result<core::ImportList>> result;
        core::listImport(*workspace, from, target, nullptr, nullptr, [&](auto found) { result = std::move(found); });
        settle();
        return std::move(result.value());
    }

    model::Result<uint64_t> begin(core::ImportSelection selection = {}, bool subfolder = false, core::ImportTarget target = {PHOTOS})
    {
        std::optional<model::Result<uint64_t>> job;
        core::startImport(*workspace, from, core::choosePhotos(list(target).value(), selection), {target, subfolder},
            [&](auto number) { job = number; });
        while (!job)
        {
            workspace->runPending();
            if (!job)
                workers->runOne();
        }
        return *job;
    }

    const core::Job & run(core::ImportSelection selection = {}, bool subfolder = false, core::ImportTarget target = {PHOTOS})
    {
        const auto job = begin(selection, subfolder, std::move(target));
        settle();
        return *workspace->jobs().find(job.value());
    }

    std::set<fs::path> imports() const
    {
        std::set<fs::path> result;
        for (const auto & [file, text] : files->files)
            if (testDrive(file) == "D:")
                result.insert(file.lexically_relative(PHOTOS).generic_string());
        return result;
    }

    std::map<fs::path, std::string> card() const
    {
        std::map<fs::path, std::string> result;
        for (const auto & [file, text] : files->files)
            if (testDrive(file) == "E:")
                result.emplace(file, text);
        return result;
    }

    /// Whatever has happened, a final name and an entry stand for a complete file.
    void expectNoHalfFilesAndNoFalseEntries(const std::map<fs::path, std::string> & originals)
    {
        EXPECT_EQ(card(), originals);
        std::set<std::string> complete;
        for (const auto & [file, text] : files->files)
            if (testDrive(file) == "D:" && file.extension() != ".phausis-copying")
            {
                EXPECT_EQ(text, originals.at(DCIM / file.filename())) << file;
                complete.insert(file.filename().string());
            }
        for (const ImportedFile & entry : imported->entries)
            EXPECT_TRUE(complete.contains(entry.name)) << entry.name;
    }

    std::shared_ptr<core::ImportSource> from = core::openFolderSource(files, nullptr, CARD);
};
}

TEST(ImportRule, KnowsFilesByNameOrTime)
{
    const auto known = [](const std::string & name, std::optional<local_seconds> time, ImportOrigin origin, local_seconds entry_time = NOON) {
        const ImportedFile entry{"IMG_0001.CR2", 100, entry_time, "", "", origin};
        return core::isImported(name, time, {&entry, 1});
    };
    EXPECT_TRUE(known("img_0001.cr2", NOON - 2s, ImportOrigin::Import));
    EXPECT_TRUE(known("IMG_0001.CR2", NOON + 3h, ImportOrigin::Import)) << "the same card in another time zone";
    EXPECT_FALSE(known("IMG_0001.CR2", NOON + 10min, ImportOrigin::Import)) << "from another camera";
    EXPECT_TRUE(known("IMG_0001.CR2", {}, ImportOrigin::Import));
    EXPECT_FALSE(known("IMG_0001.CR2", NOON + 25h, ImportOrigin::Import)) << "the numbers started again";
    EXPECT_TRUE(known("IMG_0002.CR2", NOON - 2s, ImportOrigin::Collection)) << "it was renamed";
    EXPECT_FALSE(known("IMG_0002.CR2", NOON + 3s, ImportOrigin::Collection));
    EXPECT_FALSE(known("IMG_0002.CR2", NOON, ImportOrigin::Import)) << "the next one of a burst";
}

TEST_F(Import, FolderFormat)
{
    EXPECT_EQ(core::exampleOf(core::DEFAULT_FOLDER_FORMAT), "2020/2020_08_01");
    EXPECT_EQ(core::exampleOf("{year}\\{month}"), "2020/08");
    for (const char * bad : {"", "photos", "{year}/../{month}", "{year}//{month}", "/{year}", "C:/{year}", "{year}/{place}", "{year}{",
        "{year}_{day}", "{year}/ {month}", "{year}/a?"})
        EXPECT_FALSE(core::exampleOf(bad)) << bad;

    const auto find = [&](std::string_view format = core::DEFAULT_FOLDER_FORMAT) {
        return *core::findFolderOf(*files, PHOTOS, format, DAY);
    };
    files->files[testPath("D:/pictures/2020/2020_08_011/x")] = "";
    EXPECT_EQ(find(), DAY_FOLDER);
    files->files[testPath("D:/pictures/2020/2020_08_01 Balaton/x")] = "";
    EXPECT_EQ(find(), PHOTOS / "2020/2020_08_01 Balaton");
    EXPECT_EQ(find("{year}/{year}_{month}"), PHOTOS / "2020/2020_08") << "a folder of a day is not the one of its month";
    files->files[testPath("D:/pictures/2020/2020_08_01-b/x")] = "";
    EXPECT_EQ(find(), DAY_FOLDER) << "nobody knows which one";
}

TEST_F(Import, ListsWhatIsNewForEachDay)
{
    addPair("IMG_1");
    addPair("IMG_2");
    add(DCIM / "IMG_3.JPG", "alone", NOON + 24h);
    files->files[DCIM / "MVI_4.MP4"] = "video";
    files->times[DCIM / "MVI_4.MP4"] = NOON.time_since_epoch().count();
    files->files[testPath("E:/MISC/x.CTG")] = "?";
    files->files[testPath("E:/System Volume Information/x")] = "?";
    files->files[DAY_FOLDER / "IMG_2.CR2"] = files->files[DCIM / "IMG_2.CR2"];
    files->files[DAY_FOLDER / "jpg/IMG_2.JPG"] = files->files[DCIM / "IMG_2.JPG"];
    const auto found = list();
    ASSERT_TRUE(found) << found.error().message;
    ASSERT_EQ(found->counts.days.size(), 2u);
    const core::ImportDay & day = found->counts.days[0];
    EXPECT_EQ(day.day, DAY);
    EXPECT_EQ(day.folder, DAY_FOLDER);
    EXPECT_EQ(day.known.files, 2u);
    EXPECT_EQ(day.new_files.chosen(PairChoice::Both).files, 2u);
    EXPECT_EQ(day.new_files.chosen(PairChoice::Raw).files, 1u);
    EXPECT_EQ(day.new_files.left(PairChoice::Raw).files, 1u);
    EXPECT_EQ(found->counts.days[1].new_files.chosen(PairChoice::Raw).files, 1u) << "no raw file of it stays behind";
    EXPECT_EQ(found->counts.videos, (FileAmount{1, 5}));
    EXPECT_EQ(found->counts.others, (FileAmount{1, 1}));

    std::optional<model::Result<size_t>> marked;
    core::markPhotos(*workspace, *found, {.days = core::ImportDays{DAY}, .videos = true}, true, [&](auto count) { marked = count; });
    settle();
    EXPECT_EQ(*marked, 5u) << "also the video";
    EXPECT_EQ(list()->counts.newFiles().chosen(PairChoice::Both).files, 1u);
    core::markPhotos(*workspace, *found, {.days = core::ImportDays{DAY}, .videos = true}, false, [&](auto count) { marked = count; });
    settle();
    EXPECT_EQ(*marked, 5u);
    EXPECT_TRUE(imported->entries.empty());

    std::optional<model::Result<core::ImportList>> other;
    core::changeTarget(*workspace, *found, {testPath("D:/other")}, [&](auto changed) { other = std::move(changed); });
    settle();
    EXPECT_EQ((*other)->counts.known().files, 0u);

    files->missing_folders = {DCIM};
    EXPECT_EQ(list()->counts.unread_folders, std::vector<fs::path>{DCIM});
    files->missing_folders = {DCIM, CARD};
    EXPECT_FALSE(list()) << "a card that was pulled out is not an empty card";
}

TEST_F(Import, SinglePhotosAreChosen)
{
    addPair("IMG_3", "", NOON + 2s);
    addPair("IMG_1", "", NOON + 5s);
    addPair("IMG_2", "", NOON + 24h);
    const auto found = list();
    const auto days = core::photosByDay(*found);
    ASSERT_EQ(days.size(), 2u);
    const std::vector<core::SourcePhoto> & day = days.at(DAY);
    ASSERT_EQ(day.size(), 2u);
    ASSERT_EQ(day[0].files.size(), 2u);
    EXPECT_EQ(found->files[day[0].files[0]].file.path.filename(), "IMG_3.CR2") << "by time, and the raw file first";

    const auto names = [&](const core::ImportSelection & selection) {
        std::set<std::string> result;
        for (const core::ImportPhoto & photo : core::choosePhotos(*found, selection))
            for (const core::ImportPhoto::File & file : photo.files)
                if (file.is_wanted)
                    result.insert(file.file.path.filename().string());
        return result;
    };
    EXPECT_EQ(names({.photos = std::set{day[1].photo}}), (std::set<std::string>{"IMG_1.CR2", "IMG_1.JPG"}));
    const core::ImportSelection rest{.days = core::ImportDays{DAY}, .left_out = {day[1].photo}, .choice = PairChoice::Raw};
    EXPECT_EQ(names(rest), std::set<std::string>{"IMG_3.CR2"});
    std::optional<model::Result<size_t>> marked;
    core::markPhotos(*workspace, *found, rest, true, [&](auto count) { marked = count; });
    settle();
    EXPECT_EQ(*marked, 2u);
    EXPECT_EQ(list()->counts.newFiles().chosen(PairChoice::Both).files, 4u);
}

TEST_F(Import, ProgressComesWhileTheListIsRead)
{
    for (int i = 0; i < 3; ++i)
        add(DCIM / std::format("IMG_{}.CR2", i));
    class Slow : public Camera
    {
    public:
        using Camera::Camera;
        model::Result<std::vector<fs::path>> list(const std::function<bool(core::SourceFile)> & on_file) override
        {
            return Camera::list([&](core::SourceFile file) {
                std::this_thread::sleep_for(150ms);
                return on_file(std::move(file));
            });
        }
    };
    std::vector<size_t> counts;
    core::listImport(*workspace, std::make_shared<Slow>(files), {PHOTOS}, nullptr,
        [&](const core::ImportCounts & found) { counts.push_back(found.newFiles().alone.files); }, [](const auto &) {});
    settle();
    ASSERT_FALSE(counts.empty());
    EXPECT_LT(counts.front(), 3u);
}

TEST_F(Import, CopiesPairsToTheirDaysAndRemembersThem)
{
    addPair("IMG_1");
    files->times[DCIM / "IMG_1.JPG"] += 1;
    add(DCIM / "IMG_2.JPG", "", NOON + 24h);
    const auto originals = card();
    for (const bool is_camera : {false, true})
    {
        if (is_camera)
            from = std::make_shared<Camera>(files);
        for (const core::JobItem & item : run({}, true).items)
        {
            ASSERT_TRUE(*item.result) << item.result->error().message;
            EXPECT_TRUE((*item.result)->note.empty());
        }
        EXPECT_EQ(imports(), (std::set<fs::path>{"2020/2020_08_01/IMG_1.CR2", "2020/2020_08_01/JPEG/IMG_1.JPG",
            "2020/2020_08_02/IMG_2.JPG"}));
        expectNoHalfFilesAndNoFalseEntries(originals);
        ASSERT_EQ(imported->entries.size(), 3u);
        EXPECT_EQ(imported->entries[0].name, "IMG_1.JPG") << "the raw file comes last";
        EXPECT_EQ(imported->entries[1].camera, "Canon EOS 77D");
        EXPECT_EQ(imported->entries[1].hash.size(), 16u);
        EXPECT_EQ(files->times[DAY_FOLDER / "IMG_1.CR2"], files->times[DCIM / "IMG_1.CR2"] + 1);
        EXPECT_TRUE(run().items.empty()) << "nothing is new any more";
        std::erase_if(files->files, [](const auto & file) { return testDrive(file.first) == "D:"; });
        EXPECT_TRUE(run().items.empty()) << "deleted photos do not come back";
        EXPECT_EQ(run({.choice = PairChoice::Raw, .again = true}).items.size(), 2u);
        std::erase_if(files->files, [](const auto & file) { return testDrive(file.first) == "D:"; });
        imported->entries.clear();
    }
}

TEST_F(Import, IntoAFolderThatCannotKeepDates)
{
    addPair("IMG_1");
    const fs::path left = DAY_FOLDER / "IMG_1.CR2.0000abcd-1.phausis-copying", other = DAY_FOLDER / "IMG_1.CR2.0000abcd-2.phausis-copying";
    files->files[left] = files->files[DCIM / "IMG_1.CR2"];
    files->files[other] = "not the same";
    files->keeps_dates = false;
    for (const core::JobItem & item : run().items)
        ASSERT_TRUE(*item.result) << item.result->error().message;
    EXPECT_EQ(files->files[DAY_FOLDER / "IMG_1.CR2"], files->files[DCIM / "IMG_1.CR2"]);
    EXPECT_NE(files->times[DAY_FOLDER / "IMG_1.CR2"], files->times[DCIM / "IMG_1.CR2"] + 1);
    EXPECT_FALSE(files->files.contains(left));
    EXPECT_TRUE(files->files.contains(other));
    EXPECT_EQ(files->files.size(), 5u);
    imported->entries.clear();
    EXPECT_EQ(list()->counts.newFiles().chosen(PairChoice::Both).files, 0u) << "the photos themselves tell the time";
}

TEST_F(Import, WithoutDatesNamesStayAndNothingComesTwice)
{
    files->keeps_dates = false;
    addPair("IMG_1");
    addPair("IMG_2");
    files->files[DCIM / "IMG_3.JPG"] = "no date inside";
    files->times[DCIM / "IMG_3.JPG"] = NOON.time_since_epoch().count();
    const std::string other = add(DAY_FOLDER / "IMG_2.CR2", "", NOON + 5min);
    ASSERT_EQ(other.size(), files->files[DCIM / "IMG_2.CR2"].size());
    files->times[DAY_FOLDER / "IMG_2.CR2"] = NOON.time_since_epoch().count();
    EXPECT_EQ(list()->counts.newFiles().chosen(PairChoice::Both).files, 5u) << "the date of the file there tells nothing";
    run();
    const std::set<fs::path> expected{"2020/2020_08_01/IMG_1.CR2", "2020/2020_08_01/IMG_1.JPG", "2020/2020_08_01/IMG_2.CR2",
        "2020/2020_08_01/IMG_2 (2).CR2", "2020/2020_08_01/IMG_2 (2).JPG", "2020/2020_08_01/IMG_3.JPG"};
    EXPECT_EQ(imports(), expected);
    EXPECT_EQ(files->files[DAY_FOLDER / "IMG_2.CR2"], other);
    EXPECT_EQ(files->files[DAY_FOLDER / "IMG_2 (2).CR2"], files->files[DCIM / "IMG_2.CR2"]);

    const auto copied = files->files;
    imported->entries.clear();
    EXPECT_EQ(list()->counts.known().files, 2u) << "only the pair with its own name";
    for (const bool again : {false, true})
    {
        const core::Job & job = run({.again = again});
        EXPECT_EQ(job.items.size(), again ? 5u : 3u);
        for (const core::JobItem & item : job.items)
            EXPECT_TRUE(*item.result && (*item.result)->was_there);
        EXPECT_EQ(files->files, copied);
    }
}

TEST_F(Import, ASecondCameraWithTheSameNumbersIsNotHidden)
{
    add(DCIM / "IMG_1.CR2", "one");
    run();
    files->files.erase(DCIM / "IMG_1.CR2");
    const std::string second = add(DCIM / "IMG_1.CR2", "two", NOON + 10min);
    ASSERT_EQ(second.size(), files->files[DAY_FOLDER / "IMG_1.CR2"].size());
    for (const bool is_remembered : {true, false})
    {
        if (!is_remembered)
            imported->entries.clear();
        EXPECT_EQ(list()->counts.newFiles().alone.files, 1u);
    }
    run();
    EXPECT_EQ(files->files[DAY_FOLDER / "IMG_1 (2).CR2"], second);
    EXPECT_TRUE(run().items.empty());
}

TEST_F(Import, LostPhotosCanBeImportedAgain)
{
    addPair("IMG_1");
    add(DCIM / "IMG_2.CR2");
    run();
    const auto copied = files->files;
    files->files.erase(DAY_FOLDER / "IMG_1.CR2");
    files->files.erase(DAY_FOLDER / "IMG_1.JPG");
    EXPECT_EQ(list()->counts.newFiles().chosen(core::PairChoice::Both).files, 0u);
    EXPECT_EQ(list()->counts.lost.files, 2u);

    core::ImportTarget again{PHOTOS};
    again.offers_lost = true;
    EXPECT_EQ(list(again)->counts.newFiles().chosen(core::PairChoice::Both).files, 2u);
    EXPECT_EQ(run({}, false, again).items.size(), 2u) << "the photo that is still there is left out";
    EXPECT_EQ(files->files, copied);
    EXPECT_EQ(list(again)->counts.lost.files, 0u);
}

TEST_F(Import, NeverReplacesAFile)
{
    addPair("IMG_1", "new");
    files->files[DAY_FOLDER / "IMG_1.CR2"] = "photo of another camera";
    files->files[DAY_FOLDER / "IMG_1 (2).JPG"] = "something else";
    run();
    EXPECT_EQ(files->files[DAY_FOLDER / "IMG_1.CR2"], "photo of another camera");
    EXPECT_EQ(files->files[DAY_FOLDER / "IMG_1 (2).JPG"], "something else");
    EXPECT_EQ(files->files[DAY_FOLDER / "IMG_1 (3).CR2"], files->files[DCIM / "IMG_1.CR2"]);
    EXPECT_EQ(files->files[DAY_FOLDER / "IMG_1 (3).JPG"], files->files[DCIM / "IMG_1.JPG"]) << "a pair keeps one name";
    EXPECT_EQ(files->files.size(), 6u);

    const core::Job & again = run({.again = true});
    EXPECT_TRUE((*again.items.at(0).result)->was_there);
    EXPECT_EQ(files->files.size(), 6u);
}

TEST_F(Import, ACrashAtAnyMomentLeavesNoHalfFileAndNoFalseEntry)
{
    addPair("IMG_1");
    addPair("IMG_2", "two", NOON + 5s);
    const auto originals = card();
    bool completed = false;
    int moment = 0;
    for (; !completed; ++moment)
    {
        SCOPED_TRACE(moment);
        ASSERT_LT(moment, 100);
        std::erase_if(files->files, [](const auto & file) { return testDrive(file.first) == "D:"; });
        imported->entries.clear();
        imported->is_broken = false;
        const auto job = begin({}, true);
        files->changes = 0;
        files->fail_at = moment;
        files->fail_from_there = true;
        files->in_the_middle = [&](const fs::path &) { imported->is_broken = files->changes > moment; };
        settle();
        completed = files->changes <= moment;
        expectNoHalfFilesAndNoFalseEntries(originals);

        files->fail_at.reset();
        files->in_the_middle = nullptr;
        imported->is_broken = false;
        for (const core::JobItem & item : run({}, true).items)
            EXPECT_TRUE(*item.result) << item.result->error().message;
        EXPECT_EQ(std::ranges::count_if(imports(), [](const fs::path & file) { return file.extension() != ".phausis-copying"; }), 4);
        EXPECT_EQ(list()->counts.newFiles().chosen(PairChoice::Both).files, 0u);
    }
    EXPECT_GT(moment, 20) << "each write, rename and removal was tried";
}

TEST_F(Import, ACrashBeforeTheEntryIsSeenInTheFolder)
{
    addPair("IMG_1");
    imported->is_broken = true;
    const core::Job & job = run();
    EXPECT_FALSE((*job.items[0].result)->note.empty());
    EXPECT_TRUE(imported->entries.empty());
    imported->is_broken = false;
    EXPECT_EQ(list()->counts.known().files, 2u);
}

TEST_F(Import, ABadCopyIsNotImported)
{
    addPair("IMG_1");
    const auto originals = card();
    for (const bool is_camera : {false, true})
    {
        if (is_camera)
            from = std::make_shared<Camera>(files);
        files->bad_copies = true;
        for (const core::JobItem & item : run().items)
            EXPECT_FALSE(*item.result);
        EXPECT_EQ(files->files, originals);
        EXPECT_TRUE(imported->entries.empty());
    }
    files->bad_copies = false;
    files->files[DCIM / "IMG_1.CR2"] = "damaged";
    for (const core::JobItem & item : run().items)
        EXPECT_EQ(item.result->has_value(), item.photo.path.extension() == ".JPG") << "it may be damaged by the transfer";
    from = core::openFolderSource(files, nullptr, CARD);
    EXPECT_FALSE((*run().items.at(0).result)->note.empty()) << "the original is damaged, but the user should have it";
}

TEST_F(Import, ACardThatIsPulledOutKeepsTheFinishedFiles)
{
    for (int i = 1; i < 5; ++i)
        addPair(std::format("IMG_{}", i), "", NOON + i * 10s);
    const auto originals = card();
    files->in_the_middle = [&](const fs::path & file) {
        if (file.filename() == "IMG_3.CR2")
            files->missing_folders = {CARD};
    };
    size_t failed = 0;
    for (const core::JobItem & item : run().items)
        failed += !*item.result;
    EXPECT_EQ(failed, 4u);
    EXPECT_EQ(imported->entries.size(), 4u);
    expectNoHalfFilesAndNoFalseEntries(originals);
    for (const fs::path & file : imports())
        EXPECT_NE(file.extension(), ".phausis-copying");
    files->missing_folders.clear();
    files->in_the_middle = nullptr;
    run();
    EXPECT_EQ(imports().size(), 8u) << "the next import goes on";
}

TEST_F(Import, AFileThatIsShorterThanTheListSaysIsNotImported)
{
    add(DCIM / "IMG_1.CR2", "long");
    const auto job = begin();
    add(DCIM / "IMG_1.CR2");
    settle();
    EXPECT_FALSE(*workspace->jobs().find(*job)->items[0].result);
    EXPECT_TRUE(imports().empty() && imported->entries.empty());
}

TEST_F(Import, AFullDisk)
{
    addPair("IMG_1");
    const auto originals = card();
    files->free_space = 1000;
    EXPECT_EQ(begin().error().code, ErrorCode::IoFailure);
    files->free_space = 1ull << 40;
    files->disk_full = true;
    for (const core::JobItem & item : run().items)
        EXPECT_FALSE(*item.result);
    EXPECT_EQ(files->files, originals);
    EXPECT_TRUE(imported->entries.empty());
}

TEST_F(Import, ACancelStopsInTheMiddleOfAFile)
{
    addPair("IMG_1");
    addPair("IMG_2", "", NOON + 10s);
    const auto originals = card();
    const uint64_t job = *begin();
    files->in_the_middle = [&](const fs::path & file) {
        if (file.stem() == "IMG_2")
            static_cast<void>(workspace->jobs().cancel(job));
    };
    settle();
    EXPECT_EQ(imports().size(), 2u);
    EXPECT_EQ(imported->entries.size(), 2u);
    expectNoHalfFilesAndNoFalseEntries(originals);
    for (const core::JobItem & item : workspace->jobs().find(job)->items)
        EXPECT_EQ(item.result->has_value(), item.photo.path.stem() == "IMG_1");
}

TEST_F(Import, ASourceThatHangsIsLeftAlone)
{
    addPair("IMG_1");
    const auto originals = card();
    const auto camera = std::make_shared<Camera>(files);
    camera->hangs = true;
    from = camera;
    const uint64_t job = *begin();
    std::vector<std::jthread> threads;
    while (!workers->waiting.empty())
    {
        threads.emplace_back(std::move(workers->waiting.front()));
        workers->waiting.pop_front();
    }
    static_cast<void>(workspace->jobs().cancel(job));
    const auto start = std::chrono::steady_clock::now();
    while (!workspace->jobs().isIdle() && std::chrono::steady_clock::now() < start + 10s)
    {
        workspace->runPending();
        std::this_thread::sleep_for(5ms);
    }
    EXPECT_TRUE(workspace->jobs().isIdle()) << "the program can be closed";
    camera->hangs = false;
    threads.clear();
    EXPECT_EQ(files->files, originals) << "the late thread has given nothing a name";
    EXPECT_TRUE(imported->entries.empty());
}

TEST_F(Import, RefusesAFolderOnTheSourceAndASecondImport)
{
    addPair("IMG_1");
    const auto start_to = [&](const fs::path & folder) {
        std::optional<model::Result<uint64_t>> job;
        core::startImport(*workspace, from, core::choosePhotos(list().value(), {}), {{folder}}, [&](auto number) { job = number; });
        while (!job)
        {
            workspace->runPending();
            if (!job)
                workers->runOne();
        }
        return *job;
    };
    EXPECT_EQ(start_to(testPath("E:/photos")).error().code, ErrorCode::InvalidValue);
    ASSERT_TRUE(start_to(PHOTOS));
    const auto waiting = std::exchange(workers->waiting, {});
    EXPECT_EQ(start_to(PHOTOS).error().code, ErrorCode::Busy);
    workers->waiting = waiting;
    settle();
}

TEST_F(Import, ReadsTheCollectionOnce)
{
    add(testPath("D:/pictures/2020/2020_08_01/Balaton_1.CR2"));
    add(testPath("D:/pictures/2020/2020_08_01/jpg/Balaton_1.JPG"));
    files->files[testPath("D:/pictures/2020/2020_08_01/broken.CR2")] = "?";
    files->files[testPath("D:/pictures/notes.txt")] = "?";
    const uint64_t job = *core::startReadingCollection(*workspace, PHOTOS);
    settle();
    const auto & result = *workspace->jobs().find(job)->items.at(0).result;
    ASSERT_TRUE(result) << result.error().message;
    EXPECT_EQ(result->collection.files, 3u);
    EXPECT_EQ(result->collection.added, 3u);
    EXPECT_EQ(result->collection.unreadable, 1u);
    addPair("IMG_1");
    EXPECT_EQ(list({testPath("D:/other")})->counts.known().files, 2u) << "they were renamed";
}

TEST_F(Import, OnARealDisk)
{
    const fs::path folder = fs::canonical(fs::temp_directory_path()) / std::format("phausis_import_{}",
        std::chrono::steady_clock::now().time_since_epoch().count());
    fs::create_directories(folder / "card" / "DCIM");
    fs::create_directories(folder / "pictures");
    const std::string large(3'000'000, 'x');
    const auto disk = std::make_shared<core::DiskFileSystem>();
    for (const char * name : {"a.CR2", "a.JPG"})
        std::ofstream(folder / "card" / "DCIM" / name, std::ios::binary) << large << name;
    const auto now = core::localNow();
    for (const auto files = *disk->listFiles(folder / "card" / "DCIM"); const core::ListedFile & file : files)
        EXPECT_TRUE(!file.created || std::chrono::abs(now - *file.created) < 1min);
    const auto old = fs::file_time_type::clock::now() - 1000h;
    for (const char * name : {"a.CR2", "a.JPG"})
        fs::last_write_time(folder / "card" / "DCIM" / name, old);
    const auto written = fs::last_write_time(folder / "card" / "DCIM" / "a.CR2");
    model::Metadata data;
    data.capture_time = {NOON};
    source->metadata_of = [&](const fs::path &) { return data; };
    core::Services parts = services();
    parts.disk = disk;
    {
        core::Workspace real(std::move(parts));
        const auto settle_real = [&] {
            for (real.runPending(); !workers->waiting.empty(); real.runPending())
                workers->runOne();
        };
        const auto card = core::openFolderSource(disk, source, folder / "card");
        std::optional<core::ImportList> found;
        core::listImport(real, card, {folder / "pictures"}, nullptr, nullptr, [&](auto result) { found = std::move(*result); });
        settle_real();
        ASSERT_EQ(found->files.size(), 2u);
        EXPECT_EQ(found->files[0].file.time, NOON) << "the file is only a copy";
        std::optional<uint64_t> job;
        core::startImport(real, card, core::choosePhotos(*found, {}), {{folder / "pictures"}, true}, [&](auto number) { job = *number; });
        settle_real();
        for (const core::JobItem & item : real.jobs().find(*job)->items)
            ASSERT_TRUE(*item.result) << item.result->error().message;
    }
    const fs::path day = folder / "pictures" / "2020" / "2020_08_01";
    EXPECT_EQ(fs::file_size(day / "a.CR2"), large.size() + 5);
    EXPECT_EQ(fs::last_write_time(day / "a.CR2"), written);
    EXPECT_TRUE(fs::exists(day / "JPEG" / "a.JPG"));
    EXPECT_EQ(std::distance(fs::directory_iterator(folder / "pictures"), {}), 1);
    EXPECT_EQ(std::distance(fs::directory_iterator(folder / "card" / "DCIM"), {}), 2);
    fs::remove_all(folder);
}

TEST_F(Import, OpensOnePhotoOfADesktopCameraForAllDates)
{
#ifdef _WIN32
    GTEST_SKIP() << "a desktop camera has a folder name that Windows does not allow";
#endif
    const auto taken = *core::toLocalTime(std::chrono::sys_days(std::chrono::January / 30 / 2026) + 11h);
    const auto as_utc = std::chrono::local_seconds(core::fromLocalTime(taken)->time_since_epoch());
    if (taken == as_utc)
        GTEST_SKIP() << "both clocks are the same in this time zone";
    const fs::path folder = fs::canonical(fs::temp_directory_path()) / std::format("phausis_camera_{}",
        std::chrono::steady_clock::now().time_since_epoch().count());
    const auto disk = std::make_shared<core::DiskFileSystem>();
    for (const bool is_utc : {false, true})
    {
        const fs::path camera = folder / (is_utc ? "gphoto2:host=A" : "gphoto2:host=B") / "DCIM";
        fs::create_directories(camera);
        for (const char * name : {"a.CR2", "a.JPG", "b.CR2"})
        {
            std::ofstream(camera / name) << name;
            fs::last_write_time(camera / name, core::toFileTime(*core::fromLocalTime(taken)));
        }
        int opened = 0;
        model::Metadata data;
        data.capture_time = {is_utc ? as_utc : taken};
        source->metadata_of = [&](const fs::path &) { ++opened; return data; };
        std::vector<core::SourceFile> files;
        const auto card = core::openFolderSource(disk, source, camera);
        ASSERT_TRUE(card->list([&](core::SourceFile file) { files.push_back(std::move(file)); return true; }));
        ASSERT_EQ(files.size(), 3u);
        for (const core::SourceFile & file : files)
            EXPECT_EQ(file.time, data.capture_time->local);
        EXPECT_EQ(opened, 1);
    }
    fs::remove_all(folder);
}

#if defined(__linux__) && !defined(__ANDROID__)
TEST(LinuxImportPlaces, AreCardsAndCamerasWithPhotosOnly)
{
    const fs::path root = fs::canonical(fs::temp_directory_path()) / std::format("phausis_places_{}",
        std::chrono::steady_clock::now().time_since_epoch().count());
    const auto addDrive = [&](const std::string & number, const std::string & name, const char * removable, const char * type) {
        const fs::path drive = root / "sys" / "devices" / name, partition = drive / (name + "1");
        fs::create_directories(partition);
        fs::create_directories(drive / "device");
        fs::create_directories(root / "sys" / "dev" / "block");
        std::ofstream(drive / "removable") << removable << '\n';
        std::ofstream(drive / "device" / "type") << type << '\n';
        std::ofstream(partition / "partition") << 1;
        fs::create_directory_symlink(partition, root / "sys" / "dev" / "block" / number);
    };
    addDrive("8:1", "usb", "1", "0");
    addDrive("8:17", "disk", "0", "0");
    addDrive("179:1", "reader", "0", "SD");
    addDrive("179:9", "soldered", "0", "MMC");
    addDrive("8:33", "stick", "1", "0");
    for (const char * folder : {"EOS DIGITAL/DCIM", "disk/DCIM", "SD/DCIM", "soldered/DCIM", "stick",
        "gvfs/gphoto2:host=Canon_EOS%20R6/store_1/DCIM", "gvfs/mtp:host=Phone/Music", "gvfs/smb-share:server=x/DCIM"})
        fs::create_directories(root / folder);
    std::stringstream mounts;
    const auto mount = [&](const char * number, const char * folder) {
        mounts << "36 35 " << number << " / " << root.string() << '/' << folder << " rw,noatime shared:1 - vfat /dev/x rw\n";
    };
    mount("8:1", "EOS\\040DIGITAL");
    mount("8:1", "SD");
    mount("8:17", "disk");
    mount("179:1", "SD");
    mount("179:9", "soldered");
    mount("8:33", "stick");
    EXPECT_EQ(core::cardsAmong(mounts, root / "sys"), (std::vector<core::ImportPlace>{
        {"EOS DIGITAL", {}, root / "EOS DIGITAL"}, {"SD", {}, root / "SD"}}));
    EXPECT_EQ(core::camerasAmong(root / "gvfs"), (std::vector<core::ImportPlace>{
        {"Canon EOS R6", {}, root / "gvfs/gphoto2:host=Canon_EOS%20R6/store_1"}}));
    fs::remove_all(root);
}

TEST(LinuxImportPlaces, FindsTheCamerasOnUsb)
{
    const fs::path root = fs::temp_directory_path() / "phausis_usb_test";
    fs::remove_all(root);
    const auto write = [&](const char * file, const char * text) {
        const fs::path path = root / "bus/usb/devices" / file;
        fs::create_directories(path.parent_path());
        std::ofstream(path) << text << '\n';
    };
    write("1-2/busnum", "1");
    write("1-2/devnum", "8");
    write("1-2:1.0/bInterfaceClass", "06");
    write("3-1/busnum", "3");
    write("3-1/devnum", "112");
    write("3-1:1.0/bInterfaceClass", "03");
    write("3-4:1.0/bInterfaceClass", "06");
    EXPECT_EQ(core::camerasOnUsb(root), (std::set<fs::path>{"/dev/bus/usb/001/008"}));
    EXPECT_TRUE(core::camerasOnUsb(root / "missing").empty());
    fs::remove_all(root);
}
#endif
