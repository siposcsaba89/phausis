#include <chrono>
#include <fstream>
#include <future>
#include <regex>
#include <set>
#include <gtest/gtest.h>
#include <core/param_list.h>
#include "app/icon_element.h"
#include "app/picture_source.h"
#include "app/resources.h"
#include "dev/preview_renderer.h"
#include "gpu/device.h"
#include "logic/actions.h"

using namespace std::chrono_literals;
using namespace desktop;

namespace
{
gpu::DeviceInfo device(const char * name, VkPhysicalDeviceType type, bool runs_kernels)
{
    gpu::DeviceInfo info{.name = name, .type = type, .version = VK_API_VERSION_1_2, .runs_kernels = runs_kernels,
        .family = 0};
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
        info.sensor.linearization.active_area = color::Rect2i(0, 0, 8, 4);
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
    return {number, 1, {}, {.photo = {"a.CR2"},
        .state = std::make_shared<const model::EditState>(state),
        .white_balance = color::ColorTemperature(5000.0f, 0.0f),
        .output_size = {6, 3}}};
}
}

TEST(FileUrl, KeepsEveryNameReadable)
{
    EXPECT_EQ(fileUrl(L"C:\\Users\\\u00C9va\\50% #1\\en.html"), "file:///C:/Users/\xC3\x89va/50%25%20%231/en.html");
    EXPECT_EQ(fileUrl(L"\\\\server\\photos\\en.html"), "file://server/photos/en.html");
}

TEST(ChooseDevice, PrefersTheOneThatRunsTheKernels)
{
    std::vector devices{device("integrated", VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU, true),
                        device("card", VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU, true),
                        device("old card", VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU, false)};
    EXPECT_EQ(gpu::chooseDevice(devices), &devices[1]);
    EXPECT_EQ(gpu::chooseDevice(devices, {}, true), &devices[0]);
    devices[1].runs_kernels = false;
    EXPECT_EQ(gpu::chooseDevice(devices), &devices[0]);
}

TEST(ChooseDevice, TheChosenOneIsUsedWhenItCanBe)
{
    std::vector devices{device("integrated", VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU, true),
                        device("card", VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU, true),
                        device("old card", VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU, false)};
    devices[0].id = "a";
    devices[1].id = "b";
    devices[2].id = "c";
    EXPECT_EQ(gpu::chooseDevice(devices, "a"), &devices[0]);
    EXPECT_EQ(gpu::chooseDevice(devices, "c"), &devices[1]);
    EXPECT_EQ(gpu::chooseDevice(devices, "gone"), &devices[1]);
    EXPECT_EQ(gpu::chooseDevice(devices, "INTEG"), &devices[0]);
    EXPECT_EQ(gpu::choicesOf(devices).size(), 2u);
}

TEST(UiFiles, UseOnlyActionsAndIconsThatExist)
{
    const std::string rml = readUi("main.rml") + readUi("section.rml");
    const std::set<std::string> actions = findAll(rml, R"(act\('(\w+)'\))");
    EXPECT_GE(actions.size(), 48u);
    for (const std::string & action : actions)
        EXPECT_TRUE(Action::find(action)) << action;
    for (const std::string & action : findAll(rml, R"rx("!?(?:on|enabled)_(\w+)")rx"))
        EXPECT_TRUE(Action::find(action)) << action;
    const std::set<std::string> icons = findAll(rml, R"rx(<icon name="(\w+)")rx");
    EXPECT_GE(icons.size(), 8u);
    for (const std::string & icon : icons)
        EXPECT_TRUE(IconElement::isKnown(icon)) << icon;
}

TEST(PictureSource, TheNewestRequestWins)
{
    std::atomic<int> ready = 0;
    auto renderer = std::make_shared<dev::PreviewRenderer>(std::make_shared<GreyPreview>(), 30ms);
    PictureSource pictures(renderer, [&] { ++ready; });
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
