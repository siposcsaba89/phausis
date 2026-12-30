#include <fstream>
#include <thread>
#include <core/command_list.h>
#include <core/export.h>
#include "workspace_support.h"

namespace
{
using core::Value;

const fs::path FOLDER = testPath("D:/exports");
const model::PhotoId SAME_NAME{testPath("D:/photos/a.DNG")};

class Export : public WorkspaceTest
{
protected:
    Export()
    {
        model::PhotoInfo info = photoInfo();
        info.sensor.linearization.active_area = {8, 8, 600, 400};
        addPhoto(A, info);
        info.orientation = color::Orientation::Rotate90;
        addPhoto(B, info);
        addPhoto(SAME_NAME);
    }

    Value call(std::string_view command, const Value::Object & arguments)
    {
        Value value;
        core::run(*workspace, command, arguments, Actor::Ai, [&](model::Result<Value> result) {
            ASSERT_TRUE(result) << result.error().message;
            value = std::move(*result);
        });
        settle();
        return value;
    }

    /// Returns the names of the written files.
    std::vector<fs::path> exportAll(std::vector<model::PhotoId> photos, bool replace)
    {
        const uint64_t job = core::startExport(*workspace, std::move(photos), {FOLDER, {}, {}, color::OutputSpace::Srgb, replace}).value();
        settle();
        std::vector<fs::path> names;
        for (const core::JobItem & item : workspace->jobs().find(job)->items)
            names.push_back(item.result->value().file.filename());
        return names;
    }
};
}

TEST_F(Export, JobWritesEveryPhotoItCanReadAndNoEditFile)
{
    const Value started = call("export_start", {{"photos", Value::List{testPath("D:/photos/a.CR2"), testPath("D:/photos/missing.CR2"),
        testPath("D:/photos/b.CR2")}}, {"folder", testPath("D:/exports/")}, {"longest_side", 300}, {"quality", 80}});
    EXPECT_EQ(*started.find("state"), Value("running"));
    const Value status = call("job_status", {{"job", *started.find("job")}});
    EXPECT_EQ(*status.find("state"), Value("finished"));
    const auto & photos = std::get<Value::List>(status.find("photos")->data);
    EXPECT_EQ(*photos[0].find("file"), Value(core::toUtf8((FOLDER / "a.jpg").make_preferred())));
    EXPECT_EQ(*photos[1].find("state"), Value("failed"));
    EXPECT_EQ(*photos[2].find("state"), Value("done"));
    EXPECT_EQ(files->files.at(FOLDER / "a.jpg"), "300x200 q80");
    EXPECT_EQ(files->files.at(FOLDER / "b.jpg"), "200x300 q80");
    waitForSave();
    EXPECT_FALSE(files->files.contains(editOf(A)));
    EXPECT_GE(count(EventType::JobChanged), 4);
}

TEST_F(Export, TiffIsMadeFromSixteenBits)
{
    files->files[FOLDER / "a.tif"] = "foreign";
    call("export_start", {{"photos", Value::List{testPath("D:/photos/a.CR2")}}, {"folder", testPath("D:/exports/")}, {"longest_side", 300},
        {"format", "tiff"}});
    EXPECT_EQ(files->files.at(FOLDER / "a (2).tif"), "300x200 16 bits sRGB, metadata");
    EXPECT_EQ(files->files.at(FOLDER / "a.tif"), "foreign");
    EXPECT_FALSE(files->files.contains(FOLDER / "a.jpg"));
}

TEST_F(Export, TheFileHasTheProfileOfItsPixels)
{
    call("export_start", {{"photos", Value::List{testPath("D:/photos/a.CR2")}}, {"folder", testPath("D:/exports/")}, {"longest_side", 300},
        {"format", "tiff"}, {"colours", "display-p3"}});
    EXPECT_EQ(files->files.at(FOLDER / "a.tif"), "300x200 16 bits Display P3");
    ASSERT_FALSE(renderer->requests.empty());
    EXPECT_EQ(renderer->requests.back().colours, color::OutputSpace::DisplayP3);
}

TEST_F(Export, OnlyUnchangedOwnFilesAreReplaced)
{
    using Names = std::vector<fs::path>;
    files->files[FOLDER / "a.jpg"] = "foreign";
    EXPECT_EQ(exportAll({A}, true), Names{"a (2).jpg"});
    EXPECT_EQ(exportAll({A}, true), Names{"a (2).jpg"});
    EXPECT_EQ(exportAll({A}, false), Names{"a (3).jpg"});
    ASSERT_TRUE(files->write(FOLDER / "a (2).jpg", files->files[FOLDER / "a (2).jpg"]));
    EXPECT_EQ(exportAll({A}, true), Names{"a (3).jpg"});
    files->files[EXPORT_LIST] = "damaged";
    EXPECT_EQ(exportAll({A}, true), Names{"a (4).jpg"});
    EXPECT_EQ(files->files.at(FOLDER / "a.jpg"), "foreign");
}

TEST_F(Export, OneJobNeverReplacesItsOwnFilesOrPhotos)
{
    const std::vector<fs::path> names{"a.jpg", "a (2).jpg"};
    EXPECT_EQ(exportAll({A, SAME_NAME}, true), names);
    EXPECT_EQ(exportAll({A, SAME_NAME}, true), names);
    const model::PhotoId exported{FOLDER / "a.jpg"};
    source->photos[exported] = photoInfo();
    EXPECT_EQ(exportAll({exported}, true), std::vector<fs::path>{"a (2).jpg"});
}

TEST_F(Export, ClosingFinishesTheFileBeingWrittenAndCancelsTheRest)
{
    const uint64_t number = core::startExport(*workspace, {A, B}, {FOLDER}).value();
    workspace->runPending();
    workers->runOne();
    workspace->runPending();
    ASSERT_EQ(workers->waiting.size(), 1u);
    EXPECT_EQ(writer->images, 0);
    workspace->close();
    workspace->runPending();
    EXPECT_FALSE(workspace->isClosed());
    settle();
    EXPECT_TRUE(workspace->isClosed());
    EXPECT_TRUE(files->files.contains(FOLDER / "a.jpg"));
    EXPECT_FALSE(files->files.contains(FOLDER / "b.jpg"));
    const core::Job & job = *workspace->jobs().find(number);
    EXPECT_TRUE(job.cancelled && *job.items[0].result);
    EXPECT_EQ(job.items[1].result->error().code, ErrorCode::Cancelled);
}

TEST_F(Export, TwoAtOnceKeepTheirErrorsNamesAndTheCancel)
{
    renderer->has_little_memory = false;
    const model::PhotoId missing{testPath("D:/photos/missing.CR2")};
    const uint64_t with_error = core::startExport(*workspace, {A, missing, B}, {FOLDER}).value();
    workspace->runPending();
    ASSERT_EQ(workers->waiting.size(), 2u);
    workers->runOne(1);
    settle();
    const auto & items = workspace->jobs().find(with_error)->items;
    EXPECT_EQ(items[0].result->value().file.filename(), "a.jpg");
    EXPECT_EQ(items[1].result->error().code, ErrorCode::NotFound);
    EXPECT_EQ(items[2].result->value().file.filename(), "b.jpg");

    const uint64_t cancelled = core::startExport(*workspace, {A, B, C}, {FOLDER}).value();
    workspace->runPending();
    ASSERT_EQ(workers->waiting.size(), 2u);
    ASSERT_TRUE(workspace->jobs().cancel(cancelled));
    workers->runOne(1);
    workers->runOne();
    settle();
    const core::Job & job = *workspace->jobs().find(cancelled);
    EXPECT_TRUE(job.isFinished());
    EXPECT_EQ(job.items[0].result->value().file.filename(), "a (2).jpg");
    EXPECT_EQ(job.items[1].result->value().file.filename(), "b (2).jpg");
    EXPECT_EQ(job.items[2].result->error().code, ErrorCode::Cancelled);
    EXPECT_FALSE(files->files.contains(FOLDER / "c.jpg"));

    core::startExport(*workspace, {A, SAME_NAME}, {FOLDER}).value();
    workspace->runPending();
    EXPECT_EQ(workers->waiting.size(), 1u);
    settle();
}

TEST_F(Export, DiskKeepsForeignFilesAndReplacesOwnOnes)
{
    const auto disk = std::make_shared<core::DiskFileSystem>();
    const fs::path folder = fs::temp_directory_path() / std::format("phausis_export_{}",
        uint64_t(core::randomGroupId()));
    fs::create_directories(folder);
    std::ofstream(folder / "a.jpg") << "foreign";
    FakeWriter disk_writer(disk);
    core::ExportFiles exports(disk, folder / "data" / "exports.json");
    for (int i = 0; i < 2; ++i)
    {
        std::set<fs::path> keep;
        const auto written = exports.write(disk_writer, {}, {}, {folder, "a", true}, keep);
        ASSERT_TRUE(written) << written.error().message;
        EXPECT_EQ(written->filename(), "a (2).jpg");
    }
    EXPECT_EQ(disk->read(folder / "a.jpg", 100).value(), "foreign");
    std::set<fs::path> keep;
    EXPECT_FALSE(exports.write(disk_writer, {}, {}, {folder / "missing", "a"}, keep));
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i)
        threads.emplace_back([&] { EXPECT_TRUE(exports.write(disk_writer, {}, {}, {folder, "same", true}, keep)); });
    for (std::thread & thread : threads)
        thread.join();
    EXPECT_EQ(keep.size(), 4u);
    fs::remove_all(folder);
}

TEST_F(Export, PreviewIsEncodedOnAWorker)
{
    loaded(A);
    std::optional<core::Preview> preview;
    core::renderPreview(*workspace, A, {150, {0.5f, 0.0f, 0.5f, 1.0f}},
        [&](model::Result<core::Preview> result) { preview = std::move(*result); });
    workspace->runPending();
    EXPECT_EQ(writer->images, 0);
    settle();
    ASSERT_TRUE(preview);
    EXPECT_EQ(preview->size, (model::Size{113, 150}));
    EXPECT_EQ(preview->statistics->clipped_share, 0.25f);
    EXPECT_EQ(preview->revision, loaded(A).revision());
    EXPECT_EQ(renderer->requests.back().region, (model::Rect{0.5f, 0.0f, 0.5f, 1.0f}));

    const Value large = call("render_preview", {{"photo", testPath("D:/photos/a.CR2")}, {"longest_side", 5000}});
    EXPECT_EQ(*large.find("width"), Value(600));
    EXPECT_FALSE(std::get<Value::Bytes>(large.find("image")->data).empty());
    EXPECT_EQ(std::get<Value::List>(large.find("histogram")->find("red")->data).size(), 256u);
}

TEST_F(Export, PhotoInfoHasTheUprightSize)
{
    const Value info = call("get_photo_info", {{"photo", testPath("D:/photos/b.CR2")}});
    EXPECT_EQ(*info.find("width"), Value(400));
    EXPECT_EQ(*info.find("height"), Value(600));
}

TEST_F(Export, ListPhotosFindsSavedEditsAndLoadsNothing)
{
    setExposure(B, 1.0f);
    waitForSave();
    files->read_only_folders.insert(testPath("D:/photos"));
    setExposure(C, 1.0f);
    waitForSave();
    files->files[testPath("D:/photos/notes.txt")] = "";
    const std::map<model::PhotoId, int> reads = source->reads;
    std::vector<std::pair<std::string, bool>> photos;
    const Value listed = call("list_photos", {{"folder", testPath("D:/photos/")}});
    for (const Value & photo : std::get<Value::List>(listed.find("photos")->data))
        photos.push_back({core::toUtf8(fs::path(std::get<std::string>(photo.find("photo")->data)).filename()),
            std::get<bool>(photo.find("has_edit")->data)});
    EXPECT_EQ(photos, (std::vector<std::pair<std::string, bool>>{
        {"a.CR2", false}, {"a.DNG", false}, {"b.CR2", true}, {"c.CR2", true}}));
    EXPECT_EQ(source->reads, reads);
}

TEST_F(Export, UsesTheEditsOfItsStart)
{
    setExposure(A, 1.0f);
    settle();
    ASSERT_FALSE(workspace->find(B));
    const uint64_t job = core::startExport(*workspace, {A, B}, {FOLDER}).value();
    setExposure(A, 2.0f);
    setExposure(B, 2.0f);
    settle();
    ASSERT_TRUE(workspace->jobs().find(job)->isFinished());
    std::map<model::PhotoId, float> exported;
    for (const model::RenderRequest & request : renderer->requests)
        exported[request.photo] = request.state->tone.exposure;
    EXPECT_EQ(exported, (std::map<model::PhotoId, float>{{A, 1.0f}, {B, 0.0f}}));
    EXPECT_EQ(workspace->find(A)->state()->tone.exposure, 2.0f);
}

TEST_F(Export, KnowsWhichPhotosStillWaitForIt)
{
    core::startExport(*workspace, {A}, {FOLDER}).value();
    EXPECT_TRUE(workspace->jobs().isWaiting(core::JobKind::Export, {B, A}));
    EXPECT_FALSE(workspace->jobs().isWaiting(core::JobKind::Export, {B}));
    EXPECT_FALSE(workspace->jobs().isWaiting(core::JobKind::Import, {A}));
    settle();
    EXPECT_FALSE(workspace->jobs().isWaiting(core::JobKind::Export, {A}));
}
