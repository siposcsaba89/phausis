#include <fstream>
#include <iterator>
#include <regex>
#include <thread>
#include <core/command_list.h>
#include <core/import_list.h>
#include <core/import_places.h>
#include <core/photo_import.h>
#include "simulated_camera.h"
#include "workspace_support.h"

namespace
{
using core::Value;
using std::chrono::local_seconds;

const local_seconds NOON = std::chrono::local_days(std::chrono::year(2020) / 8 / 1) + 12h;
const fs::path PHOTOS = "D:/pictures", DAY_FOLDER = "D:/pictures/2020/2020_08_01";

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
        return core::openCameraSource(camera, "Canon EOS 77D");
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
    EXPECT_TRUE(call("list_new_photos", {{"source", "camera"}, {"folder", "D:/pictures"}}));
    EXPECT_EQ(camera->opened, 1);
    EXPECT_FALSE(call("list_new_photos", {{"source", "camera:Nikon"}, {"folder", "D:/pictures"}}));
    cameras->connect("Canon EOS R6", camera);
    EXPECT_FALSE(call("list_new_photos", {{"source", "camera"}, {"folder", "D:/pictures"}})) << "which one?";
    EXPECT_TRUE(call("list_new_photos", {{"source", "camera:Canon EOS R6"}, {"folder", "D:/pictures"}}));
    EXPECT_FALSE(call("list_new_photos", {{"source", "Canon EOS R6"}, {"folder", "D:/pictures"}})) << "not a full path";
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
    EXPECT_TRUE(code.contains("WPD_RESOURCE_DEFAULT, STGM_READ,"));

    const std::set<std::string> allowed = {"Add", "Cancel", "Close", "Content", "EnumObjects", "GetDeviceDescription",
        "GetDeviceFriendlyName", "GetDevices", "GetGuidValue", "GetStream", "GetUnsignedLargeIntegerValue", "GetValue", "GetValues",
        "Next", "Open", "Properties", "Read", "RefreshDeviceList", "SetStringValue", "SetUnsignedIntegerValue", "Transfer"};
    const std::regex call("->\\s*(\\w+)\\s*\\(");
    for (std::sregex_iterator it(code.begin(), code.end(), call), end; it != end; ++it)
        EXPECT_TRUE(allowed.contains((*it)[1])) << (*it)[1];
}
