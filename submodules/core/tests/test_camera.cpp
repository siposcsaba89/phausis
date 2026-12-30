#include <fstream>
#include <iterator>
#include <regex>
#include <thread>
#include <core/command_list.h>
#include <core/import_list.h>
#include <core/import_places.h>
#include <core/import_thumbnails.h>
#include <core/photo_import.h>
#include <model/append.h>
#include "../src/import_previews.h"
#include "simulated_camera.h"
#include "workspace_support.h"

namespace
{
using core::Value;
using std::chrono::local_seconds;

const local_seconds NOON = std::chrono::local_days(std::chrono::year(2020) / 8 / 1) + 12h;
const fs::path PHOTOS = testPath("D:/pictures"), DAY_FOLDER = testPath("D:/pictures/2020/2020_08_01");

class CameraTest : public WorkspaceTest
{
protected:
    CameraTest()
    {
        files->files.clear();
        source->metadata_of = [this](const fs::path & file) -> std::optional<model::Metadata> {
            const auto text = files->read(file, 100);
            if (!text || !text->starts_with("photo "))
                return std::nullopt;
            model::Metadata data;
            data.capture_time = {NOON};
            return data;
        };
        cameras->connect("Canon EOS 77D", camera);
        places = cameras;
        start();
        for (int i = 1; i <= 4; ++i)
            camera->add(name(i), std::format("photo {}", i) + std::string(1000, 'x'), NOON + std::chrono::seconds(i));
    }

    static std::string name(int number)
    {
        return std::format("SD/DCIM/100CANON/IMG_000{}.CR2", number);
    }

    std::shared_ptr<core::ImportSource> connect()
    {
        return core::openCameraSource(camera, "Canon EOS 77D", source);
    }

    model::Result<core::ImportList> list(const std::shared_ptr<core::ImportSource> & from)
    {
        std::optional<model::Result<core::ImportList>> result;
        core::listImport(*workspace, from, {PHOTOS}, nullptr, nullptr, [&](auto found) { result = std::move(found); });
        settle();
        return std::move(result.value());
    }

    const core::Job & import(const std::shared_ptr<core::ImportSource> & from)
    {
        const auto found = list(from);
        std::optional<model::Result<uint64_t>> job;
        core::startImport(*workspace, from, core::choosePhotos(found.value(), {}), {{PHOTOS}}, [&](auto number) { job = number; });
        settle();
        return *workspace->jobs().find(job.value().value());
    }

    void limitSilence()
    {
        core::Services with_limit = services();
        with_limit.longest_silence = 600ms;
        workspace = std::make_unique<core::Workspace>(std::move(with_limit), core::WorkspaceSettings());
    }

    /// Everything on threads of its own, as in the program.
    void runUntil(const std::function<bool()> & finished)
    {
        const auto start = std::chrono::steady_clock::now();
        while (!finished() && std::chrono::steady_clock::now() < start + 20s)
        {
            workspace->runPending();
            for (; !workers->waiting.empty(); workers->waiting.pop_front())
                threads.emplace_back(std::move(workers->waiting.front()));
            std::this_thread::sleep_for(5ms);
        }
    }

    std::vector<std::string> copied() const
    {
        std::vector<std::string> result;
        for (const auto & [file, text] : files->files)
        {
            result.push_back(file.filename().string());
            EXPECT_EQ(text, camera->contents.at("SD/DCIM/100CANON/" + result.back()));
        }
        return result;
    }

    static size_t failures(const core::Job & job)
    {
        return size_t(std::ranges::count_if(job.items, [](const core::JobItem & item) { return !item.result || !*item.result; }));
    }

    std::shared_ptr<SimulatedCamera> camera = std::make_shared<SimulatedCamera>();
    std::shared_ptr<SimulatedPlaces> cameras = std::make_shared<SimulatedPlaces>();
    std::vector<std::jthread> threads;
};

std::string sourceText(const std::string & name)
{
    std::ifstream file(fs::path(CORE_SOURCES) / name, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), {});
}
}

TEST_F(CameraTest, ListsFilesAndCopiesThem)
{
    camera->add("SD/DCIM/100CANON/..", "bad name", NOON);
    const auto from = connect();
    std::vector<core::SourceFile> found;
    EXPECT_TRUE(from->list([&](core::SourceFile file) { found.push_back(std::move(file)); return true; })->empty());
    ASSERT_EQ(found.size(), 5);
    EXPECT_EQ(found[0].path, "Canon EOS 77D/SD/DCIM/100CANON/_") << "a name cannot lead to another folder";
    EXPECT_EQ(found[1].path, "Canon EOS 77D/SD/DCIM/100CANON/IMG_0001.CR2");
    EXPECT_EQ(found[1].size, 1007);
    EXPECT_EQ(found[1].time, NOON + 1s) << "the time of creation on the clock of the camera";
    ASSERT_TRUE(found[1].times.created && found[1].times.modified);
    EXPECT_LT(*found[1].times.created, *found[1].times.modified);

    camera->busy = 3;
    EXPECT_EQ(failures(import(from)), 0) << "another program had the camera for a moment";
    EXPECT_EQ(copied().size(), 4);
    EXPECT_EQ(list(connect())->counts.known().files, 4);
}

TEST_F(CameraTest, APulledCableKeepsTheFinishedFilesAndANewConnectionGoesOn)
{
    camera->block = 300;
    int reads = 0;
    camera->before_read = [&](const std::string &, size_t position) {
        if (position > 500 && ++reads == 5)
            camera->is_pulled = true;
    };
    const auto from = connect();
    const core::Job & job = import(from);
    EXPECT_GE(failures(job), 2);
    for (const core::JobItem & item : job.items)
        if (item.result && !*item.result)
            EXPECT_EQ(item.result->error().code, ErrorCode::Disconnected);
    const size_t finished = copied().size();
    EXPECT_EQ(finished + failures(job), 4);
    EXPECT_EQ(imported->entries.size(), finished);

    auto again = std::make_shared<SimulatedCamera>();
    again->objects = camera->objects;
    again->contents = camera->contents;
    EXPECT_EQ(list(from).error().code, ErrorCode::Disconnected);
    camera = again;
    EXPECT_EQ(failures(import(connect())), 0);
    EXPECT_EQ(copied().size(), 4);
}

TEST_F(CameraTest, AShortReadIsNotImported)
{
    camera->short_file = name(2);
    EXPECT_EQ(failures(import(connect())), 1);
    EXPECT_EQ(copied(), (std::vector<std::string>{"IMG_0001.CR2", "IMG_0003.CR2", "IMG_0004.CR2"}));
    EXPECT_EQ(imported->entries.size(), 3);
}

TEST_F(CameraTest, CancelEndsACallThatHangs)
{
    const auto from = connect();
    ASSERT_TRUE(list(from));
    const core::SourceFile file{"IMG_0001.CR2", name(1), 1007};
    camera->hangs = true;
    std::optional<model::Result<void>> result;
    std::thread reader([&] { result = from->read(file, [](std::string_view) { return model::Result<void>(); }); });
    const auto start = std::chrono::steady_clock::now();
    std::this_thread::sleep_for(20ms);
    while (camera->hangs && camera->cancelled == 0 && std::chrono::steady_clock::now() - start < 5s)
    {
        from->cancel();
        std::this_thread::sleep_for(50ms);
    }
    reader.join();
    ASSERT_FALSE(result->has_value());
    EXPECT_EQ(result->error().code, ErrorCode::Cancelled);
    camera->hangs = false;
    EXPECT_TRUE(from->read(file, [](std::string_view) { return model::Result<void>(); })) << "the connection still works";
    EXPECT_EQ(camera->opened, 1);
}

TEST_F(CameraTest, ThumbnailsComeOneAfterAnotherAndLeaveTheCameraFree)
{
    camera->thumbnail_of = [this](const fs::path & file) { return file == name(2) ? std::string() : std::string(7, 'j'); };
    const auto from = connect();
    const auto found = list(from);
    std::vector<std::pair<size_t, bool>> thumbnails;
    core::ImportThumbnails reader(*workspace, from, [&](size_t photo, const model::Result<model::StoredThumbnail> & thumbnail) {
        thumbnails.emplace_back(photo, thumbnail && thumbnail->image.size.width == 7);
    });
    const auto photo = [&](size_t i) { return core::ImportThumbnails::Wanted{i, {found->files[i].file}}; };
    reader.want({photo(3), photo(0)});
    reader.want({photo(2), photo(1)});
    EXPECT_TRUE(camera->thumbnails().empty()) << "nobody waits on the main thread";
    settle();
    EXPECT_EQ(thumbnails, (std::vector<std::pair<size_t, bool>>{{2, true}, {1, false}})) << "the first list is not wanted any more";
    reader.want({photo(3)});
    settle();
    EXPECT_EQ(thumbnails.size(), 3u);

    reader.want({photo(0)});
    std::optional<bool> is_free;
    reader.finish([&](bool free) { is_free = free; });
    EXPECT_FALSE(is_free) << "the thread has the camera";
    settle();
    EXPECT_EQ(is_free, true);
    EXPECT_EQ(thumbnails.size(), 3u);
    EXPECT_EQ(failures(import(from)), 0u);
}

TEST_F(CameraTest, AThumbnailThatHangsIsGivenUp)
{
    camera->thumbnail_of = [](const fs::path &) { return std::string("jpeg"); };
    const auto from = connect();
    const auto found = list(from);
    std::atomic<bool> goes_on = false;
    std::atomic<bool> is_reading = false;
    std::atomic<int> thumbnails = 0;
    camera->before_read = [&](const std::string &, size_t) {
        is_reading = true;
        while (!goes_on)
            std::this_thread::sleep_for(5ms);
    };
    core::ImportThumbnails reader(*workspace, from, [&](size_t, const auto &) { ++thumbnails; });
    reader.want({{0, {found->files[0].file}}});
    std::vector<std::jthread> threads;
    while (!workers->waiting.empty())
    {
        threads.emplace_back(std::move(workers->waiting.front()));
        workers->waiting.pop_front();
    }
    for (const auto start = std::chrono::steady_clock::now(); !is_reading && std::chrono::steady_clock::now() < start + 10s;)
        std::this_thread::sleep_for(5ms);
    EXPECT_TRUE(is_reading);
    std::optional<bool> is_free;
    reader.finish([&](bool free) { is_free = free; });
    const auto start = std::chrono::steady_clock::now();
    while (!is_free && std::chrono::steady_clock::now() < start + 10s)
    {
        workspace->runPending();
        std::this_thread::sleep_for(5ms);
    }
    EXPECT_EQ(is_free, false);
    goes_on = true;
    threads.clear();
    EXPECT_EQ(thumbnails, 0);
}

TEST_F(CameraTest, CommandsFindTheCamera)
{
    const auto call = [&](const char * command, const Value::Object & values) {
        std::optional<model::Result<Value>> result;
        core::run(*workspace, command, values, Actor::Ai, [&](model::Result<Value> answer) { result = std::move(answer); });
        settle();
        return std::move(result.value());
    };
    EXPECT_TRUE(call("list_import_sources", {}));
    EXPECT_EQ(camera->opened, 0) << "only the list of new photos opens it";
    EXPECT_TRUE(call("list_new_photos", {{"source", "camera"}, {"folder", testPath("D:/pictures")}}));
    EXPECT_EQ(camera->opened, 1);
    EXPECT_FALSE(call("list_new_photos", {{"source", "camera:Nikon"}, {"folder", testPath("D:/pictures")}}));
    cameras->connect("Canon EOS R6", camera);
    EXPECT_FALSE(call("list_new_photos", {{"source", "camera"}, {"folder", testPath("D:/pictures")}})) << "which one?";
    EXPECT_TRUE(call("list_new_photos", {{"source", "camera:Canon EOS R6"}, {"folder", testPath("D:/pictures")}}));
    const Value::Object from_camera{{"source", "camera:Canon EOS R6"}, {"folder", testPath("D:/pictures")}};
    const auto with = [&](Value::Object more) {
        model::append(more, from_camera);
        return more;
    };
    const auto listed = call("list_new_photos", with({{"photos", true}, {"days", Value::List{"2020-08-01"}}}));
    ASSERT_TRUE(listed) << listed.error().message;
    const Value & day = std::get<Value::List>(listed->find("days")->data).at(0);
    const auto & photos = std::get<Value::List>(day.find("photos")->data);
    ASSERT_EQ(photos.size(), 4u);
    const Value file = *std::get<Value::List>(photos[1].find("files")->data).at(0).find("file");
    EXPECT_EQ(call("import_photos", with({{"photos", Value::List{"Canon EOS R6/x.CR2"}}})).error().code, ErrorCode::NotFound);
    EXPECT_TRUE(call("import_photos", with({{"leave_out", Value::List{file}}})));
    settle();
    EXPECT_EQ(copied(), (std::vector<std::string>{"IMG_0001.CR2", "IMG_0003.CR2", "IMG_0004.CR2"}));
    EXPECT_FALSE(call("mark_days_imported", {{"source", "camera:Canon EOS R6"}})) << "of what?";
    EXPECT_TRUE(call("mark_days_imported", {{"source", "camera:Canon EOS R6"}, {"photos", Value::List{file}}}));
    EXPECT_EQ(imported->entries.size(), 4u);
    EXPECT_FALSE(call("list_new_photos", {{"source", "Canon EOS R6"}, {"folder", testPath("D:/pictures")}})) << "not a full path";
}

TEST_F(CameraTest, PreviewsShowPhotosBeforeTheImport)
{
    camera->thumbnail_of = [](const fs::path & file) { return file == name(2) ? std::string() : std::string(7, 'j'); };
    const auto preview = [&](const char * from, const Value::List & photos) {
        std::optional<model::Result<Value>> result;
        core::run(*workspace, "preview_new_photos", {{"source", from}, {"photos", photos}}, Actor::Ai,
            [&](model::Result<Value> answer) { result = std::move(answer); });
        settle();
        return std::move(result.value());
    };
    const std::string folder = "Canon EOS 77D/SD/DCIM/100CANON/";
    const Value::List photos{folder + "IMG_0003.CR2", folder + "IMG_0002.CR2", folder + "IMG_0009.CR2", folder + "img_0001.cr2"};
    const auto answer = preview("camera", photos);
    ASSERT_TRUE(answer) << answer.error().message;
    const auto & pictures = std::get<Value::List>(answer->find("pictures")->data);
    ASSERT_EQ(pictures.size(), 4u);
    for (const size_t i : {0, 3})
    {
        EXPECT_EQ(*pictures[i].find("file"), photos[i]);
        EXPECT_EQ(*pictures[i].find("width"), Value(7));
        EXPECT_FALSE(std::get<Value::Bytes>(pictures[i].find("image")->data).empty());
    }
    EXPECT_TRUE(std::get<std::string>(pictures[1].find("error")->data).contains("no preview"));
    EXPECT_TRUE(std::get<std::string>(pictures[2].find("error")->data).contains("not on the source"));
    EXPECT_TRUE(files->files.empty());

    EXPECT_EQ(preview("camera", Value::List(21, photos[0])).error().code, ErrorCode::InvalidValue);
    camera->before_read = [&](const std::string &, size_t) { camera->is_pulled = true; };
    EXPECT_EQ(preview("camera", photos).error().code, ErrorCode::Disconnected);
}

TEST_F(CameraTest, PreviewsAreGivenUpOnlyWhenTheCameraIsSilent)
{
    camera->thumbnail_of = [](const fs::path &) { return std::string(7, 'j'); };
    camera->thumbnail_time = 200ms;
    const fs::path folder = "Canon EOS 77D/SD/DCIM/100CANON";
    std::vector<model::Result<std::vector<core::ImportPreview>>> answers;
    limitSilence();
    const auto read = [&] {
        core::readImportPreviews(*workspace, connect(), {folder / "IMG_0001.CR2", folder / "IMG_0002.CR2", folder / "IMG_0003.CR2",
            folder / "IMG_0004.CR2"}, [&](auto answer) { answers.push_back(std::move(answer)); });
        runUntil([&, expected = answers.size() + 1] { return answers.size() == expected; });
    };
    read();
    ASSERT_EQ(answers.size(), 1u);
    EXPECT_TRUE(answers[0]) << "slow, but it answers";

    std::atomic<bool> goes_on = false;
    camera->before_read = [&](const std::string &, size_t) {
        while (!goes_on)
            std::this_thread::sleep_for(5ms);
    };
    read();
    goes_on = true;
    threads.clear();
    workspace->runPending();
    ASSERT_EQ(answers.size(), 2u) << "exactly one answer, also when the camera comes back";
    EXPECT_EQ(answers[1].error().code, ErrorCode::Disconnected);
}

TEST_F(CameraTest, SlowListIsNotTakenForSilence)
{
    limitSilence();
    camera->loading_steps = 12;
    std::optional<model::Result<Value>> answer;
    core::run(*workspace, "list_new_photos", {{"source", "camera"}, {"folder", testPath("D:/pictures")}}, Actor::Ai,
        [&](model::Result<Value> result) { answer = std::move(result); });
    runUntil([&] { return answer.has_value(); });
    ASSERT_TRUE(answer);
    EXPECT_TRUE(*answer);
}

TEST_F(CameraTest, ImportEndsWhenTheCameraIsSilentAndKeepsWhatIsComplete)
{
    limitSilence();
    std::optional<model::Result<Value>> answer;
    const auto call = [&](const char * command) {
        answer.reset();
        core::run(*workspace, command, {{"source", "camera"}, {"folder", testPath("D:/pictures")}}, Actor::Ai,
            [&](model::Result<Value> result) { answer = std::move(result); });
        runUntil([&] { return answer.has_value(); });
    };
    camera->hangs = true;
    for (const char * command : {"list_new_photos", "import_photos"})
    {
        call(command);
        ASSERT_TRUE(answer);
        EXPECT_EQ(answer->error().code, ErrorCode::Disconnected) << command;
    }
    camera->hangs = false;

    const auto originals = camera->contents;
    std::atomic<bool> goes_on = false;
    camera->block = 200;
    camera->before_read = [&](const std::string & file, size_t position) {
        std::this_thread::sleep_for(150ms);
        while (file == name(3) && position > 0 && !goes_on)
            std::this_thread::sleep_for(5ms);
    };
    files->in_the_middle = [](const fs::path &) { std::this_thread::sleep_for(900ms); };
    call("import_photos");
    ASSERT_TRUE(answer && *answer);
    const core::Job & job = *workspace->jobs().find(uint64_t(std::get<int64_t>(answer->value().find("job")->data)));
    runUntil([&] { return job.isFinished(); });
    ASSERT_TRUE(job.isFinished());
    goes_on = true;
    threads.clear();
    workspace->runPending();
    for (size_t i = 0; i < 4; ++i)
    {
        EXPECT_EQ(job.items[i].result->has_value(), i < 2) << "slow bytes and a slow target are no silence";
        if (i >= 2)
            EXPECT_EQ(job.items[i].result->error().code, ErrorCode::Disconnected);
    }
    EXPECT_EQ(copied(), (std::vector<std::string>{"IMG_0001.CR2", "IMG_0002.CR2"}));
    EXPECT_EQ(imported->entries.size(), 2u);
    EXPECT_EQ(camera->contents, originals);
}

/// The photos on the camera are perhaps the only ones, so the code that talks to it must not even be able to change them.
TEST(CameraCode, CanOnlyRead)
{
    const std::string code = sourceText("camera_windows.cpp");
    ASSERT_FALSE(code.empty());
    for (const std::string & text : {code, sourceText("import_places_windows.cpp"), sourceText("camera_source.cpp")})
        for (const char * bad : {"Delete", "Move(", "Copy", "SetValues", "SendCommand", "Commit", "CreateObject", "GENERIC_WRITE",
            "GENERIC_ALL", "STGM_WRITE", "STGM_READWRITE", "WPD_COMMAND", "IPortableDeviceService", "DeviceIoControl", "CreateFile"})
            EXPECT_FALSE(text.contains(bad)) << bad;
    EXPECT_TRUE(code.contains("{&WPD_CLIENT_DESIRED_ACCESS, GENERIC_READ}"));
    EXPECT_TRUE(code.contains("resource, STGM_READ,"));

    const std::set<std::string> allowed = {"Add", "Cancel", "Close", "Content", "EnumObjects", "GetDeviceDescription",
        "GetDeviceFriendlyName", "GetDevices", "GetGuidValue", "GetStream", "GetUnsignedLargeIntegerValue", "GetValue", "GetValues",
        "Next", "Open", "Properties", "Read", "RefreshDeviceList", "SetStringValue", "SetUnsignedIntegerValue", "Transfer"};
    const std::regex call("->\\s*(\\w+)\\s*\\(");
    for (std::sregex_iterator it(code.begin(), code.end(), call), end; it != end; ++it)
        EXPECT_TRUE(allowed.contains((*it)[1])) << (*it)[1];
}
