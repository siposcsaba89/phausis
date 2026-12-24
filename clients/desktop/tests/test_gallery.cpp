#include <gtest/gtest.h>
#include <core/file_system.h>
#include <logic/gallery.h>
#include <logic/grid.h>
#include <logic/key_commands.h>
#include <logic/photo_order.h>

using namespace desktop;

namespace
{
const GridStyle STYLE{.cell_width = 100.0f, .gap = 10.0f, .picture_ratio = 0.5f, .text_height = 40.0f};

ListedFile file(const char8_t * name, std::optional<int> seconds = std::nullopt, int64_t file_time = 0)
{
    ListedFile result({std::filesystem::path(name), 1, file_time});
    if (seconds)
        result.capture_time = std::chrono::local_seconds(std::chrono::seconds(*seconds));
    return result;
}
}

TEST(PhotoOrder, ByTimeAndByName)
{
    const std::vector<ListedFile> files{file(u8"IMG_10.CR2", 100), file(u8"img_9.CR2", 100), file(u8"IMG_1.CR2", 300),
        file(u8"IMG_2.CR2", 200)};
    EXPECT_EQ(orderOf(files, {SortBy::Time, false}, ""), (std::vector{1, 0, 3, 2}));
    EXPECT_EQ(orderOf(files, {SortBy::Time, true}, ""), (std::vector{2, 3, 0, 1}));
    EXPECT_EQ(orderOf(files, {SortBy::Name, false}, ""), (std::vector{2, 3, 1, 0}));
}

TEST(PhotoOrder, PhotosWithoutASharpnessAreAlwaysLast)
{
    std::vector<ListedFile> files{file(u8"a.CR2", 1), file(u8"b.CR2", 2), file(u8"c.CR2", 3)};
    files[0].sharpness = 5.0f;
    files[2].sharpness = 9.0f;
    files[1].mark.rating = 2;
    EXPECT_EQ(orderOf(files, {SortBy::Sharpness, true}, ""), (std::vector{2, 0, 1}));
    EXPECT_EQ(orderOf(files, {SortBy::Sharpness, false}, ""), (std::vector{0, 2, 1}));
    EXPECT_EQ(orderOf(files, {SortBy::Rating, true}, "", [](int photo) { return photo != 0; }), (std::vector{1, 2}));
}

TEST(PhotoOrder, AccentedLettersAreNextToTheirBase)
{
    const std::vector<ListedFile> files{file(u8"z.CR2"), file(u8"\u00E1g.CR2"), file(u8"\u0151sz.CR2"), file(u8"P.CR2"),
        file(u8"b.CR2"), file(u8"\u00D6r.CR2")};
    EXPECT_EQ(orderOf(files, {SortBy::Name, false}, ""), (std::vector{1, 4, 5, 2, 3, 0}));
}

TEST(PhotoOrder, SearchKnowsAccentedCapitals)
{
    const std::vector<ListedFile> files{file(u8"\u0151sz.CR2", 1), file(u8"K\u00C9P \u0150SZ.CR2", 2), file(u8"osz.CR2", 3)};
    EXPECT_EQ(orderOf(files, {SortBy::Time, false}, reinterpret_cast<const char *>(u8"\u0151sz")),
        (std::vector{0, 1}));
    EXPECT_EQ(orderOf(files, {SortBy::Time, false}, reinterpret_cast<const char *>(u8"\u0150Sz.cr")),
        (std::vector{0, 1}));
    EXPECT_TRUE(orderOf(files, {}, "x").empty());
}

TEST(PhotoLook, HasEverySettingInItsText)
{
    model::RenderRequest request;
    model::EditState state;
    const color::CameraProfile profile{};
    request.profile = std::make_shared<const color::CameraProfile>(profile);
    const auto text = [&](auto change) {
        model::EditState other = state;
        change(other);
        request.state = std::make_shared<const model::EditState>(other);
        return describeLook(request);
    };
    const std::set<std::string> texts{text([](auto &) {}), text([](auto & s) { s.tone.exposure = 0.001f; }),
        text([](auto & s) { s.colour.saturation = 6.0f; }), text([](auto & s) { s.tone.curve.points = {{0, 0}, {1, 0.5f}}; }),
        text([](auto & s) { s.tone.curve.points = {{0, 0}, {1, 0.6f}}; }), text([](auto & s) { s.process_version = 1; }),
        text([](auto & s) { s.white_balance.custom.emplace(5000.0f, 1.0f); }),
        text([](auto & s) { s.white_balance.custom.emplace(5000.0f, 2.0f); }),
        text([](auto & s) { s.framing.crop.x = 0.1f; }), text([](auto & s) { s.framing.angle = 0.01f; }),
        text([](auto & s) { s.framing.turn = 180; })};
    EXPECT_EQ(texts.size(), 11u);
}

TEST(Keys, LettersBelongToTheSearchFieldWhileTyping)
{
    EXPECT_EQ(keyCommand({.key = 'g'}, false), KeyCommand::ShowGallery);
    EXPECT_EQ(keyCommand({.key = 'g'}, true), KeyCommand::None);
    EXPECT_EQ(keyCommand({.key = KeyPress::Left}, true), KeyCommand::None);
    EXPECT_EQ(keyCommand({.key = '5'}, true), KeyCommand::None);
    EXPECT_EQ(keyCommand({.key = '5'}, false), KeyCommand::Rate5);
    EXPECT_EQ(keyCommand({.key = '0', .control = true}, false), KeyCommand::ZoomFit);
    EXPECT_EQ(keyCommand({.key = 'y'}, false), KeyCommand::ShowBefore);
    EXPECT_EQ(keyCommand({.key = '\\'}, false), KeyCommand::ShowBefore);
    EXPECT_EQ(keyCommand({.key = 'y'}, true), KeyCommand::None);
}
