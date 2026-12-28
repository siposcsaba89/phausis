#include <algorithm>
#include <nlohmann/json.hpp>
#include <color/camera_look.h>
#include <rawio/user_look_files.h>
#include "file_support.h"

using model::ErrorCode;
using nlohmann::json;

namespace
{
model::NewLook newLook(const std::string & style = "Neutral")
{
    model::NewLook look{.cameras = {"Canon EOS 77D", "Canon EOS 9000D"}, .scenes = 9, .error = 2.3456f};
    look.look.picture_style = style;
    look.look.camera_to_srgb << 1.5000004f, -0.4f, -0.1000004f, -0.2f, 1.4f, -0.2f, 0.0f, -0.2f, 1.2f;
    look.look.curve_x = {0.0f, 0.2f, 1.0f};
    look.look.curve_y = {0.0f, 0.4f, 1.0f};
    look.look.colour_stage = {{0.299f, 0.587f, 0.114f}, {1.1f, 0.0f, 0.0f, 1.1f}, {0.0f, 0.15f, 0.35f, 0.55f, 0.75f, 1.0f},
        {1.0f, 1.0f, 1.1f, 1.0f, 1.0f, 1.0f}};
    return look;
}

struct UserLooks : testing::Test
{
    std::vector<fs::path> looks() const
    {
        std::vector<fs::path> files;
        for (const auto & entry : fs::directory_iterator(user))
            if (entry.path().filename() != "choices.json")
                files.push_back(entry.path());
        return files;
    }
    static json read(const fs::path & file)
    {
        std::ifstream in(file);
        return json::parse(in);
    }
    std::string start(const std::string & style = "Neutral")
    {
        const auto listed = library.store()->list("Canon EOS 77D");
        const auto * profile = color::findStartProfile(listed, style);
        return profile ? profile->id.name : "";
    }

    TemporaryFolder folder;
    fs::path user = folder.path / "looks", bin = folder.path / "bin.json";
    rawio::UserLookFiles library{SHIPPED_PROFILES, user, fromDisk(), toDisk(), [this](const fs::path & file) -> model::Result<void> {
        fs::rename(file, bin);
        return {};
    }};
};
}

TEST_F(UserLooks, ALearnedLookIsWrittenRoundedAndReadBack)
{
    const auto first = library.add(newLook()), second = library.add(newLook());
    ASSERT_TRUE(first && second) << first.error().message;
    EXPECT_NE(first->id, second->id);
    ASSERT_EQ(looks().size(), 2u);
    EXPECT_EQ(first->label, "My look: Neutral");
    EXPECT_TRUE(first->is_own && !first->is_in_use && !first->is_provisional);
    EXPECT_EQ(first->scenes, 9);

    const auto look = library.find(first->id);
    ASSERT_TRUE(look && look->colour_stage);
    EXPECT_EQ(look->camera_to_srgb(0, 0), 1.5f);
    EXPECT_EQ(look->curve_y, newLook().look.curve_y);
    EXPECT_EQ(look->colour_stage->saturation_gain, newLook().look.colour_stage->saturation_gain);
    const json content = read(looks()[0]);
    EXPECT_EQ(content["matrix_cam_wb_to_srgb"][0], json({1.5, -0.4, -0.1}));
    EXPECT_EQ(content["fitted_from"], json::parse(R"([{"source": "photos of the owner of this look", "scenes": 9}])"));

    model::NewLook wild = newLook();
    wild.look.camera_to_srgb(0, 0) = 9.0f;
    EXPECT_FALSE(library.add(wild));
    EXPECT_EQ(looks().size(), 2u);
}

TEST_F(UserLooks, OnlyAChosenLookIsUsed)
{
    const std::string shipped = start();
    ASSERT_FALSE(shipped.empty());
    const auto first = library.add(newLook()), second = library.add(newLook()), unknown = library.add(newLook(""));
    ASSERT_TRUE(first && second && unknown);
    EXPECT_EQ(start(), shipped);
    EXPECT_EQ(library.use(unknown->id, true).error().code, ErrorCode::InvalidValue);

    ASSERT_TRUE(library.use(first->id, true));
    EXPECT_EQ(start(), first->id.name);
    ASSERT_TRUE(library.use(second->id, true));
    EXPECT_EQ(start(), second->id.name);
    EXPECT_NE(start("Auto"), second->id.name);
    const auto listed = library.list().value().looks;
    EXPECT_EQ(std::ranges::count_if(listed, [](const auto & look) { return look.is_own && look.is_in_use; }), 1);

    ASSERT_TRUE(library.use({shipped, 1}, true));
    EXPECT_EQ(start(), shipped);
    ASSERT_TRUE(library.use(first->id, true) && library.use(first->id, false));
    EXPECT_EQ(start(), shipped);
    EXPECT_FALSE(library.use({shipped, 1}, false));
}

TEST_F(UserLooks, NamesAndChoicesNeverTouchTheFileOfALook)
{
    const auto look = library.add(newLook());
    const Bytes before = readBytes(looks()[0]);
    ASSERT_TRUE(library.rename(look->id, "Soft") && library.use(look->id, true));
    EXPECT_FALSE(library.rename(look->id, ""));
    EXPECT_EQ(library.rename({"Canon EOS 77D Neutral", 1}, "x").error().code, ErrorCode::InvalidValue);
    EXPECT_EQ(readBytes(looks()[0]), before);
    EXPECT_EQ(library.store()->list("Canon EOS 77D")[0].label, "Soft");

    folder.write("looks/choices.json", std::string("damaged"));
    EXPECT_EQ(library.list().value().problems.size(), 1u);
    EXPECT_NE(start(), look->id.name);
    ASSERT_TRUE(library.use(look->id, true));
    EXPECT_EQ(looks().size(), 2u) << "the damaged file is kept";

    folder.write("looks/choices.json", std::string(R"({"format_version": 2})"));
    EXPECT_EQ(library.use(look->id, true).error().code, ErrorCode::ReadOnly);
}

TEST_F(UserLooks, ATakenNameGetsANumber)
{
    const auto first = library.add(newLook()), second = library.add(newLook());
    ASSERT_TRUE(first && second);
    EXPECT_EQ(second->label, "My look: Neutral 2");
    EXPECT_EQ(library.add(newLook())->label, "My look: Neutral 3");
    json content = read(*library.exportFile(first->id, folder.path));
    content["label"] = "From a file: " + std::string(87, 'x');
    content["name"] = "other";
    for (const auto & [scenes, ending] : {std::pair(21, "xx"), std::pair(22, " 2")})
    {
        content["scenes"] = scenes;
        const auto look = library.importFile(folder.write("other.json", content.dump()), "Copy from a friend: ");
        ASSERT_TRUE(look) << look.error().message;
        EXPECT_EQ(look->label, "Copy from a friend: " + std::string(78, 'x') + ending);
    }
}

TEST_F(UserLooks, ADeletedLookComesBackWithItsFile)
{
    const auto look = library.add(newLook());
    ASSERT_TRUE(library.use(look->id, true));
    const fs::path file = looks()[0];
    EXPECT_FALSE(library.remove({"Canon EOS 77D Neutral", 1}));
    ASSERT_TRUE(library.remove(look->id));
    EXPECT_NE(start(), look->id.name);
    EXPECT_EQ(library.remove(look->id).error().code, ErrorCode::NotFound);
    fs::rename(bin, file);
    ASSERT_TRUE(library.list());
    EXPECT_EQ(start(), look->id.name);

    ASSERT_TRUE(library.remove(look->id));
    const auto imported = library.importFile(bin);
    ASSERT_TRUE(imported) << imported.error().message;
    EXPECT_EQ(imported->id, look->id);
    EXPECT_FALSE(imported->is_in_use) << "an old choice does not count for a file from outside";
    EXPECT_EQ(library.importFile(bin).error().code, ErrorCode::AlreadyExists);
}

TEST_F(UserLooks, ASharedFileHasNoPrivateDataAndNoPowers)
{
    const auto own = library.add(newLook());
    ASSERT_TRUE(library.rename(own->id, "Soft"));
    const auto exported = library.exportFile(own->id, folder.path), again = library.exportFile(own->id, folder.path);
    ASSERT_TRUE(exported && again);
    EXPECT_NE(*exported, *again);

    json content = read(*exported);
    EXPECT_EQ(content["label"], "Soft");
    content["name"] = "choices";
    content["scenes"] = 21;
    content["default"] = true;
    content["serial"] = "123";
    content["fitted_from"][0]["file"] = "D:/me/a.CR2";
    const std::string shipped = start();
    const auto look = library.importFile(folder.write("other.json", content.dump()));
    ASSERT_TRUE(look) << look.error().message;
    EXPECT_EQ(look->label, "From a file: Soft");
    EXPECT_TRUE(look->id.name.starts_with("choices #"));
    EXPECT_EQ(library.importFile(folder.path / "other.json").error().code, ErrorCode::AlreadyExists);
    EXPECT_EQ(start(), shipped);
    EXPECT_EQ(start("Unknown"), "Canon EOS 77D Auto");
    const auto cameras = library.store()->sameCameras();
    EXPECT_EQ(std::ranges::count_if(cameras, [](const auto & names) { return std::ranges::contains(names, "Canon EOS 77D"); }), 1);
    const auto shared = library.exportFile(look->id, folder.path);
    ASSERT_TRUE(shared);
    const std::string text = read(*shared).dump();
    for (const char * hidden : {"serial", "CR2", "default"})
        EXPECT_FALSE(text.contains(hidden)) << hidden;

    fs::copy_file(folder.path / "other.json", user / "other.json");
    EXPECT_EQ(library.list().value().problems.size(), 1u) << "a file with a name as the program uses is left out";
}

TEST_F(UserLooks, DangerousFilesAreRefused)
{
    json content = read(fs::path(SHIPPED_PROFILES) / "ILCE-6300.json");
    const auto refusal = [&](const std::string & text) {
        const auto look = library.importFile(folder.write("bad.json", text));
        return look ? std::string() : look.error().message;
    };
    const auto with = [&](const char * name, const json & value) {
        json changed = content;
        changed[name] = value;
        return refusal(changed.dump());
    };
    EXPECT_NE(refusal(std::string(1 << 21, ' ')).find("too large"), std::string::npos);
    EXPECT_NE(refusal(std::string(1 << 19, '[')).find("nested"), std::string::npos);
    EXPECT_NE(with("matrix_cam_wb_to_srgb", {{3, -1, -1}, {0, 1, 0}, {0, 0, 1}}), "");
    EXPECT_NE(with("label", std::string(101, 'x')), "");
    EXPECT_NE(with("label", "a\nb"), "");
    EXPECT_NE(with("cameras", {std::string(65, 'x')}), "");
    EXPECT_NE(with("cameras", std::vector<std::string>(33, "x")), "");
    EXPECT_FALSE(fs::exists(user));
    EXPECT_EQ(with("label", std::string(100, 'x')), "");
}
