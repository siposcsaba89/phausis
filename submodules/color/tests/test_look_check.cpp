#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <color/look_check.h>

namespace
{
template <size_t N>
void copyNumbers(const nlohmann::json & from, std::array<float, N> & to)
{
    const auto values = from.is_array() && from[0].is_array() ? from.flatten() : from;
    size_t i = 0;
    for (const auto & value : values)
        to.at(i++) = value.get<float>();
}

color::CameraLookData readLook(const std::filesystem::path & path)
{
    const auto json = nlohmann::json::parse(std::ifstream(path));
    color::CameraLookData look;
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            look.camera_to_srgb(row, column) = json["matrix_cam_wb_to_srgb"][row][column];
    look.curve_x = json["tone_curve"]["x"].get<std::vector<float>>();
    look.curve_y = json["tone_curve"]["y"].get<std::vector<float>>();
    if (json.contains("colour_stage"))
    {
        look.colour_stage.emplace();
        copyNumbers(json["colour_stage"]["luma_weights"], look.colour_stage->luma_weights);
        copyNumbers(json["colour_stage"]["chroma_matrix_cb_cr"], look.colour_stage->chroma_matrix);
        copyNumbers(json["colour_stage"]["saturation"]["luma"], look.colour_stage->saturation_luma);
        copyNumbers(json["colour_stage"]["saturation"]["gain"], look.colour_stage->saturation_gain);
    }
    return look;
}

std::string errorOf(const color::CameraLookData & look)
{
    const auto checked = color::checkLook(look);
    return checked ? "" : checked.error();
}
}

TEST(LookCheck, AcceptsEveryShippedLook)
{
    int count = 0;
    for (const auto & entry : std::filesystem::directory_iterator(PROFILES_DIR))
        if (entry.path().extension() == ".json")
        {
            EXPECT_EQ(errorOf(readLook(entry.path())), "") << entry.path();
            ++count;
        }
    EXPECT_GE(count, 12);
}

TEST(LookCheck, RefusesImpossibleLooks)
{
    const color::CameraLookData good = readLook(std::filesystem::path(PROFILES_DIR) / "Canon_EOS_77D.json");
    ASSERT_EQ(errorOf(good), "");

    color::CameraLookData look = good;
    std::swap(look.curve_y[40], look.curve_y[60]);
    EXPECT_EQ(errorOf(look), "the tone curve must rise");
    look = good;
    look.camera_to_srgb.row(0) << 4.0f, -4.0f, 1.0f;
    EXPECT_EQ(errorOf(look), "a matrix value is out of range");
    look = good;
    look.camera_to_srgb(1, 1) = NAN;
    EXPECT_NE(errorOf(look), "");
    look = good;
    look.colour_stage->chroma_matrix = {0.0f, 1.0f, -1.0f, 0.0f};
    EXPECT_EQ(errorOf(look), "skin or other common colours change too much");
}
