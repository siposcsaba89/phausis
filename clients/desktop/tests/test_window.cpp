#include <chrono>
#include <fstream>
#include <future>
#include <regex>
#include <set>
#include <gtest/gtest.h>
#include <core/param_list.h>
#include "app/icon_element.h"
#include "app/picture_source.h"
#include "dev/preview_renderer.h"
#include "gpu/device.h"
#include "logic/window_content.h"

using namespace std::chrono_literals;
using namespace desktop;

namespace
{
gpu::DeviceInfo device(uint8_t id, VkPhysicalDeviceType type, uint32_t family = 0)
{
    gpu::DeviceInfo info{.name = std::to_string(id), .type = type, .version = VK_API_VERSION_1_2, .family = family};
    info.uuid[0] = id;
    info.extensions = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    return info;
}

std::string readUi(const std::string & name)
{
    std::ifstream file(std::string(UI_FOLDER) + "/" + name);
    return {std::istreambuf_iterator<char>(file), {}};
}

std::set<std::string> findAll(const std::string & text, const std::string & pattern)
{
    const std::regex regex(pattern);
    std::set<std::string> found;
    for (auto it = std::sregex_iterator(text.begin(), text.end(), regex); it != std::sregex_iterator(); ++it)
        found.insert((*it)[1]);
    return found;
}

class GreyPreview : public model::PhotoSource
{
public:
    model::Result<model::PhotoInfo> readInfo(const model::PhotoId &) override
    {
        model::PhotoInfo info;
        info.sensor.size = {8, 4};
        return info;
    }
    model::Result<std::vector<std::byte>> readSensorData(const model::PhotoId &) override
    {
        return {};
    }
    model::Result<model::Image> readPreview(const model::PhotoId &, int32_t) override
    {
        return model::Image{{8, 4}, model::OutputFormat::Rgb8, std::vector<std::byte>(8 * 4 * 3, std::byte(100))};
    }
};

PictureRequest request(uint64_t number, float exposure = 0.0f)
{
    model::EditState state;
    state.tone.exposure = exposure;
    return {number, 1, {.photo = {"a.CR2"},
        .state = std::make_shared<const model::EditState>(state),
        .white_balance = color::ColorTemperature(5000.0f, 0.0f),
        .output_size = {6, 3}}};
}
}

TEST(ChooseDevice, PrefersTheOneOfTheRenderer)
{
    const std::vector devices{device(1, VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU),
                              device(2, VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU)};
    EXPECT_EQ(gpu::chooseDevice(devices, devices[1].uuid), &devices[1]);
    EXPECT_EQ(gpu::chooseDevice(devices, std::nullopt), &devices[0]);
    EXPECT_EQ(gpu::chooseDevice(devices, gpu::DeviceUuid{9}), &devices[0]);
}

TEST(ChooseDevice, SkipsDevicesThatCannotShowTheWindow)
{
    std::vector devices{device(1, VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU, gpu::DeviceInfo::NO_FAMILY),
                        device(2, VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU), device(3, VK_PHYSICAL_DEVICE_TYPE_CPU)};
    devices[1].version = VK_API_VERSION_1_1;
    EXPECT_EQ(gpu::chooseDevice(devices, devices[0].uuid), &devices[2]);
    devices[2].extensions.clear();
    EXPECT_EQ(gpu::chooseDevice(devices, std::nullopt), nullptr);
}

TEST(UiFiles, UseOnlyActionsAndIconsThatExist)
{
    const std::string rml = readUi("main.rml");
    const std::set<std::string> actions = findAll(rml, R"(act\('(\w+)'\))");
    EXPECT_EQ(actions.size(), 10u);
    for (const std::string & action : actions)
        EXPECT_TRUE(findAction(action)) << action;
    const std::set<std::string> icons = findAll(rml, R"rx(<icon name="(\w+)")rx");
    EXPECT_GE(icons.size(), 8u);
    for (const std::string & icon : icons)
        EXPECT_TRUE(IconElement::isKnown(icon)) << icon;
}

TEST(UiFiles, TheStructureNamesNoSetting)
{
    const std::string rml = readUi("main.rml");
    ASSERT_FALSE(rml.empty());
    for (const core::ParamInfo & info : core::paramList())
    {
        EXPECT_EQ(rml.find(info.name), std::string::npos) << info.name;
        EXPECT_EQ(rml.find(">" + std::string(info.label)), std::string::npos) << info.label;
    }
}

TEST(UiFiles, StylesNameOnlySettingsThatExist)
{
    for (const std::string & param : findAll(readUi("controls.rcss"), R"rx(param="(\w+)")rx"))
        EXPECT_TRUE(core::findParam(param)) << param;
}

TEST(RendererPictures, TheNewestRequestWins)
{
    std::atomic<int> ready = 0;
    auto renderer = std::make_shared<dev::PreviewRenderer>(std::make_shared<GreyPreview>(), 30ms);
    RendererPictures pictures(renderer, [&] { ++ready; });
    for (uint64_t number = 1; number <= 20; ++number)
        pictures.request(request(number, float(number) * 0.05f));
    uint64_t shown = 0;
    while (shown < 20)
    {
        if (const std::optional<FinishedPicture> finished = pictures.take())
        {
            EXPECT_GT(finished->number, shown);
            shown = finished->number;
            ASSERT_TRUE(finished->picture);
            const model::Image & image = std::get<model::Image>(*finished->picture);
            EXPECT_EQ(image.size, (model::Size{6, 3}));
            if (shown == 20)
                EXPECT_GT(int(image.pixels[0]), 130);
        }
        std::this_thread::sleep_for(1ms);
    }
    EXPECT_LE(renderer->finished(), 2);
    EXPECT_LE(ready, 2);
}

TEST(RendererPictures, ResultsAfterItsEndAreHarmless)
{
    auto renderer = std::make_shared<dev::PreviewRenderer>(std::make_shared<GreyPreview>(), 20ms);
    std::atomic<int> ready = 0;
    {
        RendererPictures pictures(renderer, [&] { ++ready; });
        pictures.request(request(1));
    }
    std::promise<void> done;
    model::RenderRequest last = request(2).render;
    renderer->render(last, [&](const auto &) { done.set_value(); });
    EXPECT_EQ(done.get_future().wait_for(5s), std::future_status::ready);
}
