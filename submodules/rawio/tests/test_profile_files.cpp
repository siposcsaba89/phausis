#include <algorithm>
#include <map>
#include <nlohmann/json.hpp>
#include <color/camera_look.h>
#include <rawio/profile_files.h>
#include "file_support.h"

using nlohmann::json;

namespace
{
json lookFile(const std::string & name = "Test Standard", int version = 1)
{
    return {{"name", name}, {"version", version}, {"label", "Standard"}, {"default", true}, {"cameras", {"Test 1", "Test 1b"}},
        {"quality", "good"}, {"picture_style", "Standard"},
        {"matrix_cam_wb_to_srgb", {{1.5, -0.4, -0.1}, {-0.2, 1.4, -0.2}, {0.0, -0.2, 1.2}}},
        {"tone_curve", {{"x", {0, 0.2, 1}}, {"y", {0, 0.4, 1}}}}};
}

color::CameraProfile testCamera()
{
    color::CameraProfile base;
    const Eigen::Matrix3f forward = color::forwardMatrixFromSrgb(Eigen::Matrix3f::Identity());
    base.calibration_temperatures = {3000.0f, 6500.0f};
    for (float temperature : base.calibration_temperatures)
        base.T_ColorMatrices.push_back(color::colorMatrixFromForward(forward, temperature, {0.5f, 1.0f, 0.6f}));
    return base;
}

rawio::ProfileFiles read(const fs::path & path)
{
    return rawio::readProfileFiles(fromDisk(), std::array{path});
}
}

TEST(ProfileFiles, TheShippedOnesAreComplete)
{
    const rawio::ProfileFiles files = read(SHIPPED_PROFILES);
    EXPECT_TRUE(files.problems.empty()) << files.problems.front();
    EXPECT_EQ(files.store->list("ILCE-6300"),
        (std::vector<color::ProfileInfo>{{{"ILCE-6300 Standard", 1}, "Camera look: Standard", "Standard", true, true}}));
    const auto listed = files.store->list("Canon EOS 77D");
    ASSERT_EQ(listed.size(), 2u);
    EXPECT_EQ(listed[0].id, (color::ProfileId{"Canon EOS 77D Auto", 1}));
    EXPECT_FALSE(listed[0].provisional);
    EXPECT_EQ(files.store->list("Canon EOS Rebel T7i"), listed);
    EXPECT_TRUE(files.store->list("Unknown").empty());
}

/// Saved edits keep their look only as long as these stay the same.
TEST(ProfileFiles, TheShippedOnesNeverChange)
{
    const std::map<std::string, std::string> before = {
        {"Canon EOS 700D", "embedded-2691a2e2419b654a"},
        {"Canon EOS 77D", "embedded-a974996cc7cb6d04"},
        {"E-M10MarkII", "embedded-9ab375b1a9dc4c43"},
        {"E-M1MarkII", "embedded-fe2b71428519830f"},
        {"E-M1MarkIII", "embedded-c3b3ca9ba1676c16"},
        {"ILCE-6300", "embedded-59032b5c69e785d3"},
        {"ILCE-7M2", "embedded-ce6e685e30d7c7f0"},
        {"ILCE-7M3", "embedded-c407919e6f840eb0"},
        {"ILCE-7M4", "embedded-4e0b9d3da1f44bd0"},
        {"ILCE-9M3", "embedded-785fff46867b531d"},
        {"OM-1", "embedded-39e6a0fbbf71f1d0"},
    };
    const rawio::ProfileFiles files = read(SHIPPED_PROFILES);
    for (const auto & [camera, content] : before)
    {
        const auto listed = files.store->list(camera);
        ASSERT_EQ(std::ranges::count(listed, true, &color::ProfileInfo::camera_default), 1) << camera;
        const auto standard = std::ranges::find(listed, true, &color::ProfileInfo::camera_default);
        const auto profile = files.store->build(standard->id, testCamera());
        ASSERT_TRUE(profile) << profile.error();
        EXPECT_EQ(color::contentId(*profile).name, content) << camera;
    }
}

TEST(ProfileFiles, NeutralLookOfThe77DIsForPhotosInThatStyle)
{
    const rawio::ProfileFiles files = read(SHIPPED_PROFILES);
    const auto listed = files.store->list("Canon EOS 77D");
    const auto neutral = std::ranges::find(listed, color::ProfileId{"Canon EOS 77D Neutral", 1}, &color::ProfileInfo::id);
    ASSERT_NE(neutral, listed.end());
    EXPECT_FALSE(neutral->camera_default);
    EXPECT_EQ(neutral->picture_style, "Neutral");
    EXPECT_EQ(color::contentId(files.store->build(neutral->id, testCamera()).value()).name,
        "embedded-4c83482fdc63334e");
}

TEST(ProfileFiles, WrongFilesAreLeftOutWithAMessage)
{
    TemporaryFolder folder;
    folder.write("good.json", lookFile().dump());
    folder.write("ignored.txt", std::string("no profile"));
    const std::pair<const char *, std::function<void(json &)>> changes[] = {
        {"no_name", [](json & j) { j.erase("name"); }},
        {"no_version", [](json & j) { j.erase("version"); }},
        {"version_zero", [](json & j) { j["version"] = 0; }},
        {"version_text", [](json & j) { j["version"] = "1"; }},
        {"version_large", [](json & j) { j["version"] = 5000000000; }},
        {"no_cameras", [](json & j) { j.erase("cameras"); }},
        {"camera_number", [](json & j) { j["cameras"] = {"Test 1", 5}; }},
        {"default_text", [](json & j) { j["default"] = "yes"; }},
        {"no_matrix", [](json & j) { j.erase("matrix_cam_wb_to_srgb"); }},
        {"short_matrix", [](json & j) { j["matrix_cam_wb_to_srgb"] = {1, 0, 0}; }},
        {"singular_matrix", [](json & j) { j["matrix_cam_wb_to_srgb"] = {1, 1, 1, 1, 1, 1, 1, 1, 1}; }},
        {"curve_order", [](json & j) { j["tone_curve"]["x"] = {0, 1, 0.5}; }},
        {"curve_text", [](json & j) { j["tone_curve"]["y"] = {0, "a", 1}; }},
        {"large_number", [](json & j) { j["tone_curve"]["y"] = {0, 1e300, 1}; }},
        {"map_size", [](json & j) { j["hue_sat_map"] = {{"dims", {1e9, 1e9, 1e9}}, {"data", {0, 1, 1}}}; }},
        {"list", [](json & j) { j = json::array({1, 2}); }},
    };
    for (const auto & [name, change] : changes)
    {
        json content = lookFile(name);
        change(content);
        folder.write(std::string(name) + ".json", content.dump());
    }
    folder.write("cut_off.json", lookFile("cut").dump().substr(0, 100));
    folder.write("empty.json", std::string());

    const rawio::ProfileFiles files = read(folder.path);
    EXPECT_EQ(files.problems.size(), std::size(changes) + 2);
    for (const auto & [name, change] : changes)
        EXPECT_TRUE(std::ranges::any_of(files.problems, [&](const std::string & problem) {
            return problem.starts_with(std::string(name) + ".json: ");
        })) << name;
    ASSERT_EQ(files.store->list("Test 1b").size(), 1u);
    EXPECT_EQ(files.store->list("Test 1b")[0].id, (color::ProfileId{"Test Standard", 1}));
}

TEST(ProfileFiles, ANameAndVersionBelongToOneContent)
{
    TemporaryFolder folder;
    folder.write("a.json", lookFile().dump());
    folder.write("b.json", lookFile().dump(2));
    json changed = lookFile();
    changed["tone_curve"]["y"] = {0, 0.5, 1};
    folder.write("c.json", changed.dump());
    changed["version"] = 2;
    folder.write("d.json", changed.dump());

    const rawio::ProfileFiles files = read(folder.path);
    ASSERT_EQ(files.problems.size(), 1u);
    EXPECT_TRUE(files.problems[0].starts_with("c.json: ")) << files.problems[0];
    const auto listed = files.store->list("Test 1");
    ASSERT_EQ(listed.size(), 2u);
    EXPECT_EQ(listed[0].id.version, 1);
    EXPECT_EQ(listed[1].id.version, 2);
    EXPECT_NE(color::contentId(files.store->build(listed[0].id, testCamera()).value()),
        color::contentId(files.store->build(listed[1].id, testCamera()).value()));
}

TEST(ProfileFiles, OptionalFieldsHaveDefaults)
{
    TemporaryFolder folder;
    json content = lookFile();
    for (const char * name : {"label", "default", "quality", "picture_style"})
        content.erase(name);
    const rawio::ProfileFiles files = read(folder.write("a.json", content.dump()));
    EXPECT_EQ(files.store->list("Test 1"),
        (std::vector<color::ProfileInfo>{{{"Test Standard", 1}, "Test Standard", std::nullopt, true, false}}));
}

TEST(ProfileFiles, AMissingFolderIsReported)
{
    TemporaryFolder folder;
    const rawio::ProfileFiles files = read(folder.path / "missing");
    EXPECT_EQ(files.problems.size(), 1u);
    ASSERT_TRUE(files.store);
    EXPECT_TRUE(files.store->list("Test 1").empty());
    EXPECT_FALSE(files.store->build({"Test Standard", 1}, testCamera()));
}
