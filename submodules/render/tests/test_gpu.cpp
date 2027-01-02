#include <algorithm>
#include <atomic>
#include <cstring>
#include <format>
#include <fstream>
#include <functional>
#include <random>
#include <thread>
#ifdef _WIN32
#define NOMINMAX
#include <Windows.h>
#include <Psapi.h>
#endif
#include <color/levels.h>
#include <color/mosaic.h>
#include <model/geometry.h>
#include <render/gpu_renderer.h>
#include "napalm_gpu.h"
#include "request_support.h"
#include "scheduler.h"

namespace
{
const model::Size SENSOR{640, 480};
const model::PhotoId PHOTO{"noise"}, PATCHES{"patches"}, OTHER{"other"};

const color::MosaicInfo RGGB{.pattern = color::MosaicInfo::PATTERN_RGGB, .data_format = color::SampleType::UInt16};
const color::MosaicInfo XTRANS{.pattern = color::MosaicInfo::PATTERN_XTRANS, .data_format = color::SampleType::UInt16, .xtrans{
    1, 0, 1, 1, 2, 1, 2, 1, 2, 0, 1, 0, 1, 0, 1, 1, 2, 1, 1, 2, 1, 1, 0, 1, 0, 1, 0, 2, 1, 2, 1, 2, 1, 1, 0, 1}};

/// From the values of the red, green and blue pixels.
template <typename ColourAt>
std::vector<std::byte> mosaic(model::Size size, ColourAt colour_at, const color::MosaicInfo & pattern = RGGB)
{
    std::vector<uint16_t> samples(size_t(size.width) * size.height);
    for (int32_t y = 0; y < size.height; ++y)
        for (int32_t x = 0; x < size.width; ++x)
            samples[size_t(y) * size.width + x] = colour_at(x, y)[size_t(color::colourAt(pattern, x, y))];
    const auto bytes = std::as_bytes(std::span(samples));
    return {bytes.begin(), bytes.end()};
}

std::vector<std::byte> noise(model::Size size, uint32_t seed)
{
    std::mt19937 random(seed);
    return mosaic(size, [&](int32_t x, int32_t y) {
        const uint16_t brightness = uint16_t(512 + (x * 20 + y * 5) % 15000);
        return std::array<uint16_t, 3>{uint16_t(brightness + random() % 500), uint16_t(brightness + random() % 900), brightness};
    });
}

/// The left half has the levels 1/2, 1/4, 1/8 and the right half 1/8, 1/2, 1.
std::vector<std::byte> patches(model::Size size)
{
    const auto level = [](float value) { return uint16_t(512 + value * (16000 - 512)); };
    return mosaic(size, [&](int32_t x, int32_t) {
        return x < size.width / 2 ? std::array{level(0.5f), level(0.25f), level(0.125f)}
                                  : std::array{level(0.125f), level(0.5f), level(1.0f)};
    });
}

std::shared_ptr<TestSource> testSource()
{
    auto source = std::make_shared<TestSource>();
    source->add(PHOTO, testInfo(SENSOR.width, SENSOR.height), noise(SENSOR, 1));
    source->add(OTHER, testInfo(500, 300), noise({500, 300}, 2));
    source->add(PATCHES, testInfo(SENSOR.width, SENSOR.height), patches(SENSOR));
    return source;
}

model::RenderRequest fullRequest(const model::PhotoId & photo, model::Size size, Priority priority, OutputFormat format)
{
    auto profile = testProfile();
    profile->hue_sat_map = {testTable(6, 5, 1), testTable(6, 5, 1)};
    profile->look_table = std::make_shared<color::HueSatMap>(testTable(6, 5, 3));
    auto full = request(photo, size, priority);
    full.profile = profile;
    full.format = format;
    full.region = {0.1f, 0.05f, 0.8f, 0.9f};
    auto state = std::make_shared<model::EditState>();
    state->tone.exposure = 0.4f;
    state->detail = NO_DETAIL;
    full.state = state;
    return full;
}

const napalm::ContextOptions NO_CACHE{.cache_folder = {}};

std::unique_ptr<render::GpuPhoto> load(render::Gpu & gpu, TestSource & source, const model::PhotoId & photo)
{
    return gpu.load(*source.readInfo(photo), *source.readSensorData(photo), false);
}

struct Rendered
{
    std::vector<std::byte> pixels;
    render::StripStatistics statistics;
};

Rendered renderInStrips(render::Gpu & gpu, const render::GpuPhoto & photo, const render::RenderSetup & setup, int32_t rows)
{
    const model::Size size = setup.output_size;
    const size_t row_bytes = size.width * render::pixelSize(setup.format);
    Rendered rendered{std::vector<std::byte>(row_bytes * size.height)};
    for (int32_t row = 0; row < size.height; row += rows)
    {
        const render::Strip strip{row, std::min(rows, size.height - row)};
        render::StripStatistics part;
        gpu.render(photo, setup, strip, std::span(rendered.pixels).subspan(row * row_bytes, strip.rows * row_bytes), &part);
        for (size_t channel = 0; channel < 3; ++channel)
            for (size_t bin = 0; bin < 256; ++bin)
                rendered.statistics.histogram[channel][bin] += part.histogram[channel][bin];
        rendered.statistics.clipped += part.clipped;
    }
    return rendered;
}

void check(VkResult result)
{
    if (result != VK_SUCCESS)
        throw std::runtime_error("Vulkan error " + std::to_string(int(result)));
}

std::vector<VkPhysicalDevice> allDevices()
{
    static const VkInstance instance = [] {
        check(volkInitialize());
        const VkApplicationInfo application{.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_2};
        const VkInstanceCreateInfo info{.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &application};
        VkInstance created = nullptr;
        check(vkCreateInstance(&info, nullptr, &created));
        volkLoadInstance(created);
        return created;
    }();
    uint32_t count = 0;
    check(vkEnumeratePhysicalDevices(instance, &count, nullptr));
    std::vector<VkPhysicalDevice> devices(count);
    check(vkEnumeratePhysicalDevices(instance, &count, devices.data()));
    return devices;
}

struct WindowDevice
{
    explicit WindowDevice(VkPhysicalDevice physical, bool borrows_memory = false)
    {
        const uint32_t family = napalm::vulkan::computeFamily(physical);
        const napalm::vulkan::KernelFeatures features(physical);
        std::vector<const char *> extensions(features.extensions.begin(), features.extensions.end());
        if (borrows_memory)
            extensions.push_back(napalm::vulkan::BORROWING_EXTENSION);
        const float priority = 1.0f;
        const VkDeviceQueueCreateInfo queue{.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = family,
            .queueCount = 1, .pQueuePriorities = &priority};
        const VkDeviceCreateInfo info{.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &features.basic,
            .queueCreateInfoCount = 1, .pQueueCreateInfos = &queue, .enabledExtensionCount = uint32_t(extensions.size()),
            .ppEnabledExtensionNames = extensions.data()};
        shared.borrows_memory = borrows_memory;
        shared.physical = physical;
        shared.family = family;
        check(vkCreateDevice(physical, &info, nullptr, &shared.device));
        volkLoadDeviceTable(&vk, shared.device);
        vk.vkGetDeviceQueue(shared.device, family, 0, &shared.queue);
    }
    ~WindowDevice() { vk.vkDestroyDevice(shared.device, nullptr); }
    WindowDevice(const WindowDevice &) = delete;
    WindowDevice & operator=(const WindowDevice &) = delete;

    VkDeviceMemory allocate(const VkMemoryRequirements & needs, VkMemoryPropertyFlags wanted) const
    {
        VkPhysicalDeviceMemoryProperties memory;
        vkGetPhysicalDeviceMemoryProperties(shared.physical, &memory);
        for (uint32_t type = 0; type < memory.memoryTypeCount; ++type)
        {
            if (!(needs.memoryTypeBits & 1u << type) || (memory.memoryTypes[type].propertyFlags & wanted) != wanted)
                continue;
            const VkMemoryAllocateInfo info{.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = needs.size,
                .memoryTypeIndex = type};
            VkDeviceMemory allocated = nullptr;
            check(vk.vkAllocateMemory(shared.device, &info, nullptr, &allocated));
            return allocated;
        }
        throw std::runtime_error("no fitting memory");
    }

    napalm::vulkan::SharedDevice shared;
    VolkDeviceTable vk{};
};

class TestWindowImage : public render::WindowImage
{
public:
    TestWindowImage(const WindowDevice & device, model::Size size) : m_device(device), m_size(size)
    {
        const VkImageCreateInfo info{.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
            .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = {uint32_t(size.width), uint32_t(size.height), 1}, .mipLevels = 1,
            .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT};
        const VolkDeviceTable & vk = device.vk;
        check(vk.vkCreateImage(device.shared.device, &info, nullptr, &m_image));
        VkMemoryRequirements needs;
        vk.vkGetImageMemoryRequirements(device.shared.device, m_image, &needs);
        m_memory = device.allocate(needs, 0);
        check(vk.vkBindImageMemory(device.shared.device, m_image, m_memory, 0));
        const VkImageViewCreateInfo view{.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = m_image,
            .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = info.format, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        check(vk.vkCreateImageView(device.shared.device, &view, nullptr, &m_view));
    }
    ~TestWindowImage() override
    {
        m_device.vk.vkDestroyImageView(m_device.shared.device, m_view, nullptr);
        m_device.vk.vkDestroyImage(m_device.shared.device, m_image, nullptr);
        m_device.vk.vkFreeMemory(m_device.shared.device, m_memory, nullptr);
    }

    VkImage image() const override { return m_image; }
    VkImageView view() const override { return m_view; }

    std::vector<std::byte> read() const
    {
        const VolkDeviceTable & vk = m_device.vk;
        const VkDevice device = m_device.shared.device;
        std::vector<std::byte> pixels(size_t(m_size.width) * m_size.height * 4);
        const VkBufferCreateInfo buffer_info{.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = pixels.size(),
            .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT};
        VkBuffer buffer = nullptr;
        check(vk.vkCreateBuffer(device, &buffer_info, nullptr, &buffer));
        VkMemoryRequirements needs;
        vk.vkGetBufferMemoryRequirements(device, buffer, &needs);
        const VkDeviceMemory memory = m_device.allocate(needs, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        check(vk.vkBindBufferMemory(device, buffer, memory, 0));
        const VkCommandPoolCreateInfo pool_info{.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = m_device.shared.family};
        VkCommandPool pool = nullptr;
        check(vk.vkCreateCommandPool(device, &pool_info, nullptr, &pool));
        const VkCommandBufferAllocateInfo commands_info{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool,
            .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1};
        VkCommandBuffer commands = nullptr;
        check(vk.vkAllocateCommandBuffers(device, &commands_info, &commands));
        const VkCommandBufferBeginInfo begin{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        check(vk.vkBeginCommandBuffer(commands, &begin));
        const VkImageMemoryBarrier barrier{.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT, .oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = m_image, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        vk.vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
        const VkBufferImageCopy place{.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
            .imageExtent = {uint32_t(m_size.width), uint32_t(m_size.height), 1}};
        vk.vkCmdCopyImageToBuffer(commands, m_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &place);
        check(vk.vkEndCommandBuffer(commands));
        const VkSubmitInfo submit{.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &commands};
        check(vk.vkQueueSubmit(m_device.shared.queue, 1, &submit, nullptr));
        check(vk.vkQueueWaitIdle(m_device.shared.queue));
        void * data = nullptr;
        check(vk.vkMapMemory(device, memory, 0, pixels.size(), 0, &data));
        std::memcpy(pixels.data(), data, pixels.size());
        vk.vkDestroyCommandPool(device, pool, nullptr);
        vk.vkDestroyBuffer(device, buffer, nullptr);
        vk.vkFreeMemory(device, memory, nullptr);
        return pixels;
    }
private:
    const WindowDevice & m_device;
    const model::Size m_size;
    VkImage m_image = nullptr;
    VkDeviceMemory m_memory = nullptr;
    VkImageView m_view = nullptr;
};

/// Fails once, when the number of calls has counted down to zero.
class FailingGpu : public render::Gpu
{
public:
    explicit FailingGpu(std::atomic<int> & calls_until_failure) : m_calls(calls_until_failure), m_gpu(NO_CACHE) {}

    model::Size maxImageSize() const override { return m_gpu.maxImageSize(); }
    bool hasLittleMemory() const override { return m_gpu.hasLittleMemory(); }
    std::unique_ptr<render::GpuPhoto> load(const model::PhotoInfo & info, std::span<const std::byte> samples, bool with_highlights) override
    {
        return m_gpu.load(info, samples, with_highlights);
    }
    bool hasHighlights(const render::GpuPhoto & photo, bool rebuilt) const override { return m_gpu.hasHighlights(photo, rebuilt); }
    bool hasDetail(const render::GpuPhoto & photo, const render::DetailSettings & settings) const override
    {
        return m_gpu.hasDetail(photo, settings);
    }
    void chooseDetail(render::GpuPhoto & photo, const render::DetailSettings & settings, const render::DetailSettings * other) override
    {
        m_gpu.chooseDetail(photo, settings, other);
    }
    bool hasTwoDetails(const render::GpuPhoto & photo) const override { return m_gpu.hasTwoDetails(photo); }
    void dropOtherDetail(render::GpuPhoto & photo) override { m_gpu.dropOtherDetail(photo); }
    bool improveDetail(render::GpuPhoto & photo, const render::DetailSettings & settings, const render::DetailSettings * other) override
    {
        return m_gpu.improveDetail(photo, settings, other);
    }
    bool canSharpen(const render::GpuPhoto & photo, const render::DetailSettings & settings) const override
    {
        return m_gpu.canSharpen(photo, settings);
    }
    size_t keptBytes(const render::GpuPhoto & photo) const override { return m_gpu.keptBytes(photo); }
    uint64_t bytesForDetail(const render::GpuPhoto & photo, const render::DetailSettings & settings, const render::DetailSettings * other) const override
    {
        return m_gpu.bytesForDetail(photo, settings, other);
    }
    void dropKeptDetail(render::GpuPhoto & photo) override { m_gpu.dropKeptDetail(photo); }
    void dropBuffers() override { m_gpu.dropBuffers(); }
    void render(const render::GpuPhoto & photo, const render::RenderSetup & setup, const render::Strip & strip,
        std::span<std::byte> pixels, render::StripStatistics * statistics) override
    {
        if (--m_calls == 0)
            throw napalm::Error("lost on purpose");
        m_gpu.render(photo, setup, strip, pixels, statistics);
    }
    void render(const render::GpuPhoto &, const render::RenderSetup &, const render::Strip &,
        const render::WindowImage &, render::StripStatistics *) override
    {
        throw std::logic_error("there is no window");
    }
    std::vector<Eigen::Vector3f> read(const render::GpuPhoto & photo, const render::PixelRect & area) override
    {
        return m_gpu.read(photo, area);
    }
    std::vector<float> readSensor(const render::GpuPhoto & photo, const render::PixelRect & area) override
    {
        return m_gpu.readSensor(photo, area);
    }
private:
    std::atomic<int> & m_calls;
    render::NapalmGpu m_gpu;
};

#ifdef _WIN32
size_t privateMemory()
{
    PROCESS_MEMORY_COUNTERS_EX counters{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters), sizeof(counters));
    return counters.PrivateUsage;
}
#endif
}

TEST(GpuStrips, AreIdenticalToOnePiece)
{
    const auto source = testSource();
    render::NapalmGpu gpu(NO_CACHE);
    const auto photo = load(gpu, *source, PHOTO);
    for (const Priority priority : {Priority::VisiblePreview, Priority::Export})
    {
        for (const OutputFormat format : {OutputFormat::Rgb8, OutputFormat::Rgba8, OutputFormat::Rgb16})
        {
            for (const model::Size size : {model::Size{333, 251}, model::Size{1500, 700}})
            {
                const auto setup = render::prepareRender(fullRequest(PHOTO, size, priority, format), testInfo(SENSOR.width, SENSOR.height));
                const Rendered whole = renderInStrips(gpu, *photo, setup, size.height);
                EXPECT_GT(std::ranges::max(whole.pixels), std::byte(100));
                for (const int32_t rows : {1, 16, 77})
                {
                    if (rows == 1 && size.width > 1000)
                        continue;
                    const Rendered strips = renderInStrips(gpu, *photo, setup, rows);
                    EXPECT_TRUE(strips.pixels == whole.pixels) << size.width << " wide, " << rows << " rows";
                    EXPECT_EQ(strips.statistics.histogram, whole.statistics.histogram);
                    EXPECT_EQ(strips.statistics.clipped, whole.statistics.clipped);
                }
            }
        }
    }
}

TEST(GpuWindowImage, IsTheSamePictureAsWithoutAWindow)
{
    const model::PhotoInfo info = testInfo(SENSOR.width, SENSOR.height);
    const auto source = testSource();
    int devices = 0;
    for (const VkPhysicalDevice physical : allDevices())
    {
        const napalm::DeviceInfo described = napalm::vulkan::describeDevice(physical);
        if (!described.missing.empty())
            continue;
        SCOPED_TRACE(described.name);
        ++devices;
        const WindowDevice device(physical);
        render::NapalmGpu gpu({.cache_folder = {}, .vulkan_device = &device.shared});
        const auto photo = load(gpu, *source, PHOTO);
        const model::Size size{1501, 333};
        const auto plain = fullRequest(PHOTO, size, Priority::VisiblePreview, OutputFormat::Rgba8);
        const auto change = [&](auto edit) {
            model::RenderRequest request = plain;
            auto state = std::make_shared<model::EditState>(*plain.state);
            edit(*state);
            request.state = state;
            return render::prepareRender(request, info);
        };
        render::RenderSetup with_look = render::prepareRender(plain, info);
        with_look.look_curve = with_look.tone_curve;
        with_look.look_stage = {0.299f, 0.587f, 0.114f, 1.772f, 0.0f, 0.0f, 1.402f, 0.0f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f, 1.0f, 1.1f, 1.2f, 1.1f, 1.0f, 0.9f};
        with_look.user_curve = {0.0f, 0.6f, 1.0f};
        render::RenderSetup with_curve = render::prepareRender(plain, info);
        with_curve.user_curve = {0.0f, 0.6f, 1.0f};
        render::RenderSetup with_look_and_light = change([](model::EditState & state) { state.tone.shadows = 60.0f; });
        with_look_and_light.look_curve = with_look.look_curve;
        with_look_and_light.look_stage = with_look.look_stage;
        for (const render::RenderSetup & setup : {render::prepareRender(plain, info), with_curve, with_look, with_look_and_light,
                 change([](model::EditState & state) { state.tone.shadows = 60.0f; }),
                 change([](model::EditState & state) { state.tone.exposure = 4.0f; }),
                 change([](model::EditState & state) {
                     state.tone.contrast = 20.0f;
                     state.local_adjustments = {{model::LinearShape{{0.2f, 0.1f}, {0.6f, 0.9f}}, {.exposure = -1.5f, .highlights = -60.0f}},
                         {model::RadialShape{{0.6f, 0.5f}, 0.2f, 0.1f, 30.0f, 0.6f}, {.contrast = 30.0f, .shadows = 50.0f, .saturation = 40.0f}}};
                 })})
        {
            const Rendered expected = renderInStrips(gpu, *photo, setup, size.height);
            for (const int32_t rows : {size.height, 64})
            {
                const TestWindowImage image(device, size);
                render::StripStatistics statistics;
                for (int32_t row = 0; row < size.height; row += rows)
                {
                    render::StripStatistics part;
                    gpu.render(*photo, setup, {row, std::min(rows, size.height - row)}, image, &part);
                    for (size_t channel = 0; channel < 3; ++channel)
                        for (size_t bin = 0; bin < 256; ++bin)
                            statistics.histogram[channel][bin] += part.histogram[channel][bin];
                    statistics.clipped += part.clipped;
                }
                EXPECT_TRUE(image.read() == expected.pixels) << rows << " rows";
                EXPECT_EQ(statistics.histogram, expected.statistics.histogram);
                EXPECT_EQ(statistics.clipped, expected.statistics.clipped);
            }
        }
    }
    EXPECT_GT(devices, 0);
}

TEST(GpuBorrowedMemory, GivesTheSameResults)
{
    model::PhotoInfo plain = testInfo(SENSOR.width, SENSOR.height), with_table = plain;
    for (int i = 0; i < 40000; ++i)
        with_table.sensor.linearization.linearization_table.push_back(uint16_t(std::sqrt(i / 40000.0) * 16000));
    const std::vector<std::byte> samples = noise(SENSOR, 1);
    int devices = 0;
    for (const VkPhysicalDevice physical : allDevices())
    {
        const napalm::DeviceInfo described = napalm::vulkan::describeDevice(physical);
        if (!described.missing.empty() || !napalm::vulkan::canBorrowMemory(physical))
            continue;
        SCOPED_TRACE(described.name);
        ++devices;
        const WindowDevice copying(physical), borrowing(physical, true);
        render::NapalmGpu usual({.cache_folder = {}, .vulkan_device = &copying.shared});
        render::NapalmGpu direct({.cache_folder = {}, .vulkan_device = &borrowing.shared});
        for (const model::PhotoInfo & info : {plain, with_table})
        {
            const auto expected = usual.load(info, samples, false), photo = direct.load(info, samples, false);
            const color::Rect2i & area = info.sensor.linearization.active_area;
            const render::PixelRect all{0, 0, area.w, area.h};
            EXPECT_TRUE(direct.readSensor(*photo, all) == usual.readSensor(*expected, all));
        }
    }
    if (devices == 0)
        GTEST_SKIP() << "no graphics device can use the memory of the program";
}

TEST(GpuStrips, SchedulerGivesTheSameImage)
{
    const auto source = testSource();
    const auto full = fullRequest(PHOTO, {3000, 2000}, Priority::Export, OutputFormat::Rgb16);
    std::vector<std::byte> whole;
    {
        render::NapalmGpu gpu(NO_CACHE);
        whole = renderInStrips(gpu, *load(gpu, *source, PHOTO), render::prepareRender(full, testInfo(SENSOR.width, SENSOR.height)), 2000).pixels;
    }
    render::GpuRenderer renderer(source);
    ImageAnswer answer;
    renderer.render(full, answer.done());
    ASSERT_TRUE(answer.succeeded());
    EXPECT_TRUE(answer.get()->image.pixels == whole);
}

TEST(GpuFormats, HaveTheSameColours)
{
    render::GpuRenderer renderer(testSource());
    std::map<OutputFormat, std::vector<std::byte>> images;
    for (const OutputFormat format : {OutputFormat::Rgb8, OutputFormat::Rgba8, OutputFormat::Rgb16})
    {
        ImageAnswer answer;
        renderer.render(fullRequest(PHOTO, {333, 251}, Priority::VisiblePreview, format), answer.done());
        ASSERT_TRUE(answer.succeeded());
        images[format] = answer.get()->image.pixels;
        ASSERT_EQ(images[format].size(), 333 * 251 * render::pixelSize(format));
    }
    int dithered = 0;
    for (size_t pixel = 0; pixel < 333 * 251; ++pixel)
    {
        ASSERT_EQ(images[OutputFormat::Rgba8][pixel * 4 + 3], std::byte(255));
        for (size_t channel = 0; channel < 3; ++channel)
        {
            const int value = int(images[OutputFormat::Rgb8][pixel * 3 + channel]);
            ASSERT_EQ(int(images[OutputFormat::Rgba8][pixel * 4 + channel]), value);
            uint16_t wide;
            std::memcpy(&wide, &images[OutputFormat::Rgb16][(pixel * 3 + channel) * 2], 2);
            ASSERT_NEAR(wide / 65535.0 * 255.0, value, 0.76);
            dithered += std::abs(wide / 65535.0 * 255.0 - value) > 0.51;
        }
    }
    EXPECT_GT(dithered, 1000);
}

TEST(GpuUserCurve, WorksOnTheValuesOfThePictureWithoutIt)
{
    render::GpuRenderer renderer(testSource());
    const auto values = [&](std::vector<Eigen::Vector2f> points) {
        auto edited = fullRequest(PHOTO, {333, 251}, Priority::VisiblePreview, OutputFormat::Rgb16);
        auto state = std::make_shared<model::EditState>(*edited.state);
        state->tone.exposure = -2.0f;
        state->tone.curve.points = std::move(points);
        edited.state = state;
        ImageAnswer answer;
        renderer.render(edited, answer.done());
        const std::vector<std::byte> & pixels = answer.get().value().image.pixels;
        std::vector<uint16_t> result(pixels.size() / 2);
        std::memcpy(result.data(), pixels.data(), pixels.size());
        return result;
    };
    const std::vector<uint16_t> plain = values({});
    EXPECT_TRUE(values({{0.0f, 0.0f}, {1.0f, 1.0f}}) == plain);
    EXPECT_TRUE(values({{0.0f, 0.0f}, {0.3f, 0.3f}, {0.65f, 0.65f}, {1.0f, 1.0f}}) == plain);

    std::vector<uint16_t> sorted = plain;
    std::ranges::sort(sorted);
    const float input = sorted[sorted.size() / 4] / 65535.0f;
    ASSERT_GT(input, 0.1f);
    ASSERT_LT(input, 0.9f);
    const Eigen::Vector2f point(input, input * 0.7f);
    const std::vector<uint16_t> curved = values({{0.0f, 0.0f}, point, {1.0f, 1.0f}});
    int found = 0;
    for (size_t i = 0; i < plain.size(); ++i)
    {
        if (std::abs(plain[i] / 65535.0f - point.x()) > 1e-4f)
            continue;
        ++found;
        ASSERT_NEAR(curved[i] / 65535.0f, point.y(), 3e-4f);
    }
    EXPECT_GT(found, 10);
}

TEST(GpuDemosaic, KeepsGreyLinesGreyInEveryPattern)
{
    const model::Size size{96, 80};
    const Eigen::Vector3f neutral(0.5f, 1.0f, 0.7f);
    std::mt19937 random(5);
    std::vector<float> lines(size.width);
    for (float & line : lines)
        line = float(random() % 690) / 1000.0f; // more would look clipped, because there is no noise
    render::NapalmGpu gpu(NO_CACHE);
    for (const auto pattern : {color::MosaicInfo::PATTERN_RGGB, color::MosaicInfo::PATTERN_GRBG,
             color::MosaicInfo::PATTERN_GBRG, color::MosaicInfo::PATTERN_BGGR})
    {
        model::PhotoInfo info = testInfo(size.width, size.height);
        info.as_shot_neutral = neutral;
        info.sensor.mosaic.pattern = pattern;
        for (const bool upright : {true, false})
        {
            std::vector<uint16_t> samples;
            for (int32_t y = 0; y < size.height; ++y)
                for (int32_t x = 0; x < size.width; ++x)
                    samples.push_back(uint16_t(std::lround(512 + 15488 * lines[upright ? x : y] *
                        neutral[(y + int(pattern) / 2) % 2 + (x + int(pattern) % 2) % 2])));
            const auto photo = gpu.load(info, std::as_bytes(std::span(samples)), false);
            const std::vector<Eigen::Vector3f> colours = gpu.read(*photo, {0, 0, size.width, size.height});
            float worst = 0.0f;
            for (int32_t y = 8; y < size.height - 8; ++y)
                for (int32_t x = 8; x < size.width - 8; ++x)
                    worst = std::max(worst, (colours[size_t(y) * size.width + x] - neutral * lines[upright ? x : y]).cwiseAbs().maxCoeff());
            EXPECT_LT(worst, 5e-4f) << "pattern " << int(pattern) << (upright ? ", upright" : ", level");
        }
    }
}

TEST(GpuDemosaic, HasNoDarkEdgeBesideABrightColour)
{
    const model::Size size{96, 80};
    model::PhotoInfo info = testInfo(size.width, size.height);
    info.as_shot_neutral = Eigen::Vector3f(1.0f, 1.0f, 1.0f);
    const Eigen::Vector3f green(0.1f, 0.6f, 0.1f);
    const Eigen::Vector3f red(0.2f, 0.01f, 0.01f);
    std::vector<uint16_t> samples;
    for (int32_t y = 0; y < size.height; ++y)
        for (int32_t x = 0; x < size.width; ++x)
            samples.push_back(uint16_t(std::lround(512 + 15488 * (x + y < 88 ? green : red)[y % 2 + x % 2])));
    render::NapalmGpu gpu(NO_CACHE);
    const auto photo = gpu.load(info, std::as_bytes(std::span(samples)), false);
    const std::vector<Eigen::Vector3f> colours = gpu.read(*photo, {0, 0, size.width, size.height});
    float darkest = 1.0f;
    for (int32_t y = 8; y < size.height - 8; ++y)
        for (int32_t x = 8; x < size.width - 8; ++x)
            darkest = std::min(darkest, colours[size_t(y) * size.width + x].minCoeff());
    EXPECT_GT(darkest, -0.03f); // -0.067 when it works on linear values
}

TEST(GpuDemosaic, XTransKeepsSmoothColoursInEveryTile)
{
    const model::Size size{1100, 220};
    model::PhotoInfo info = testInfo(size.width, size.height);
    info.as_shot_neutral = {0.5f, 1.0f, 0.7f};
    info.sensor.mosaic = XTRANS;
    const auto colour_at = [&](int32_t x, int32_t y) { return Eigen::Vector3f(0.1f + 0.3f * x / size.width, 0.4f + 0.2f * y / size.height, 0.2f); };
    const std::vector<std::byte> samples = mosaic(size, [&](int32_t x, int32_t y) {
        const Eigen::Vector3f colour = colour_at(x, y);
        return std::array{uint16_t(512 + 15488 * colour[0]), uint16_t(512 + 15488 * colour[1]), uint16_t(512 + 15488 * colour[2])};
    }, XTRANS);
    render::NapalmGpu gpu(NO_CACHE);
    const auto photo = gpu.load(info, samples, false);
    for (const bool has_detail : {false, true})
    {
        const render::DetailSettings settings{.brightness = 1.0f, .colour = 1.0f};
        while (has_detail && !gpu.hasDetail(*photo, settings))
            ASSERT_TRUE(gpu.improveDetail(*photo, settings, nullptr));
        const std::vector<Eigen::Vector3f> colours = gpu.read(*photo, {0, 0, size.width, size.height});
        float worst = 0.0f;
        for (int32_t y = 8; y < size.height - 8; ++y)
            for (int32_t x = 8; x < size.width - 8; ++x)
                worst = std::max(worst, (colours[size_t(y) * size.width + x] - colour_at(x, y)).cwiseAbs().maxCoeff());
        EXPECT_LT(worst, 1e-3f) << (has_detail ? "with detail work" : "without detail work");
    }
}

TEST(GpuLevels, GreyIsGreyWithAnotherBlackAtEachPlace)
{
    const model::Size size{120, 90};
    for (const color::MosaicInfo & mosaic : {RGGB, XTRANS})
    {
        model::PhotoInfo info = testInfo(size.width, size.height);
        info.sensor.mosaic = mosaic;
        const int32_t side = mosaic.pattern == XTRANS.pattern ? 6 : 2;
        color::BlackOffsets black{.pattern_columns = side, .pattern_rows = side, .pattern = {}};
        for (int32_t i = 0; i < side * side; ++i)
            black.pattern.push_back(float(500 + i * 7 % 40));
        for (int32_t x = 0; x < size.width; ++x)
            black.columns.push_back(float(x % 5));
        for (int32_t y = 0; y < size.height; ++y)
            black.rows.push_back(float(y % 3));
        std::vector<uint16_t> samples;
        for (int32_t y = 0; y < size.height; ++y)
            for (int32_t x = 0; x < size.width; ++x)
                samples.push_back(uint16_t(150 + black.pattern[size_t(y % side * side + x % side)] + black.columns[size_t(x)] + black.rows[size_t(y)]));
        const float grey = 150.0f / (16000.0f - color::largestOffset(black));
        color::setBlack(info.sensor.linearization, black);

        render::NapalmGpu gpu(NO_CACHE);
        const auto photo = gpu.load(info, std::as_bytes(std::span(samples)), false);
        const render::PixelRect all{0, 0, size.width, size.height};
        for (const Eigen::Vector3f & colour : gpu.read(*photo, all))
            ASSERT_LT((colour.array() - grey).abs().maxCoeff(), 3e-5f) << colour.transpose();
        std::vector<float> row(size_t(size.width));
        color::SampleReader(mosaic, info.sensor.linearization, std::as_bytes(std::span(samples)), size.width).read(0, 7, row);
        for (const float value : row)
            ASSERT_NEAR(value, grey, 1e-6f);
    }
}

TEST(GpuLevels, BlownAreaIsNeutralWithoutRepairWhenGreenClipsFirst)
{
    const model::Size size{400, 80};
    model::PhotoInfo info = testInfo(size.width, size.height);
    info.as_shot_neutral = {0.5f, 1.0f, 0.7f};
    const std::vector<std::byte> samples = mosaic(size, [&](int32_t x, int32_t) {
        return x < size.width / 2 ? std::array<uint16_t, 3>{14000, 13440, 14000} : std::array<uint16_t, 3>{2512, 4512, 3312};
    });
    const auto source = std::make_shared<TestSource>();
    source->add(PHOTO, info, samples);
    render::GpuRenderer renderer(source);
    auto wanted = request(PHOTO, size);
    auto profile = testProfile();
    wanted.white_balance = color::asShotWhiteBalance(info.as_shot_neutral, *profile);
    wanted.format = OutputFormat::Rgb8;
    ImageAnswer answer;
    renderer.render(wanted, answer.done());
    const auto & pixels = answer.get().value().image.pixels;
    const size_t at = (size_t(40) * size.width + 100) * 3;
    for (size_t channel = 0; channel < 3; ++channel)
        EXPECT_EQ(std::to_integer<int>(pixels[at + channel]), 255);
}

class GpuHighlights : public testing::TestWithParam<color::MosaicInfo>
{
};
INSTANTIATE_TEST_SUITE_P(Mosaics, GpuHighlights, testing::Values(RGGB, XTRANS),
    [](const auto & test) { return test.param.pattern == XTRANS.pattern ? "XTrans" : "Bayer"; });

TEST_P(GpuHighlights, AreRebuiltFromTheOtherChannelsAndNeutralWithoutThem)
{
    const model::Size size{800, 160};
    const Eigen::Vector3f neutral(0.5f, 1.0f, 0.7f), warm(1.0f, 0.9f, 0.7f);
    model::PhotoInfo info = testInfo(size.width, size.height);
    info.as_shot_neutral = neutral;
    info.sensor.mosaic = GetParam();
    const auto brightness = [&](int32_t x) { return 0.5f + 3.0f * float(x) / float(size.width); };
    const std::vector<std::byte> samples = mosaic(size, [&](int32_t x, int32_t) {
        std::array<uint16_t, 3> colour;
        for (int i = 0; i < 3; ++i)
            colour[size_t(i)] = uint16_t(512 + 15488 * std::min(brightness(x) * neutral[i] * warm[i], 1.0f));
        return colour;
    }, GetParam());
    render::NapalmGpu gpu(NO_CACHE);
    const auto rebuilt = gpu.load(info, samples, true), clipped = gpu.load(info, samples, false);
    const render::PixelRect row{0, 80, size.width, 1};
    const auto after = gpu.read(*rebuilt, row), before = gpu.read(*clipped, row);
    for (int32_t x = 10; x < size.width - 10; ++x)
    {
        const Eigen::Vector3f colour = after[size_t(x)].cwiseQuotient(neutral);
        const float expected = brightness(x);
        if (expected < 1.0f)
            EXPECT_LT((after[size_t(x)] - before[size_t(x)]).cwiseAbs().maxCoeff(), 1e-3f) << x;
        else if (expected > 1.15f && expected < 1.35f)
            EXPECT_LT((colour / expected - warm).cwiseAbs().maxCoeff(), 0.06f) << x << ", green is clipped";
        else if (expected > 2.3f)
            EXPECT_LT(colour.maxCoeff() - colour.minCoeff(), 0.01f * colour.maxCoeff()) << x << ", all are clipped";
    }
}

TEST_P(GpuHighlights, AreNeutralInAnotherWhiteBalanceWithoutThem)
{
    const model::Size size{120, 120};
    model::PhotoInfo info = testInfo(size.width, size.height);
    info.as_shot_neutral = {0.5f, 1.0f, 0.7f};
    info.sensor.mosaic = GetParam();
    render::NapalmGpu gpu(NO_CACHE);
    const auto photo = gpu.load(info, mosaic(size, [](int32_t, int32_t) { return std::array<uint16_t, 3>{16000, 16000, 16000}; }, GetParam()), true);
    auto wanted = request(PHOTO, size);
    wanted.white_balance.setTempTint(3000.0f, 0.0f);
    wanted.format = OutputFormat::Rgb8;
    auto state = std::make_shared<model::EditState>(*wanted.state);
    state->tone.exposure = -3.0f;
    state->detail.highlights = true;
    wanted.state = state;
    const auto pixels = renderInStrips(gpu, *photo, render::prepareRender(wanted, info), size.height).pixels;
    const size_t middle = (size_t(60) * size.width + 60) * 3;
    EXPECT_LT(std::to_integer<int>(pixels[middle]), 230);
    for (size_t channel = 1; channel < 3; ++channel)
        EXPECT_NEAR(std::to_integer<int>(pixels[middle + channel]), std::to_integer<int>(pixels[middle]), 1);
}

TEST(GpuDetail, RemovesNoiseAndCanBeTakenBack)
{
    const model::Size size{1100, 300}; // two tiles
    std::mt19937 random(3);
    std::normal_distribution<float> normal;
    model::PhotoInfo info = testInfo(size.width, size.height);
    info.noise = model::SensorNoise{2e-3f, 2e-5f};
    const std::vector<std::byte> samples = mosaic(size, [&](int32_t, int32_t) {
        std::array<uint16_t, 3> colour;
        for (uint16_t & value : colour)
            value = uint16_t(512 + (0.1f + std::sqrt(0.1f * 2e-3f + 2e-5f) * normal(random)) * (16000 - 512));
        return colour;
    });
    render::NapalmGpu gpu(NO_CACHE);
    const auto photo = gpu.load(info, samples, false);
    const render::PixelRect area{10, 10, 1080, 280};
    const auto deviation = [&](const std::vector<Eigen::Vector3f> & colours) {
        Eigen::Array3f sum = Eigen::Array3f::Zero(), squares = Eigen::Array3f::Zero();
        for (const Eigen::Vector3f & colour : colours)
        {
            sum += colour.array();
            squares += colour.array().square();
        }
        const Eigen::Array3f mean = sum / float(colours.size());
        EXPECT_NEAR(mean.mean(), 0.1f, 0.002f);
        return (squares / float(colours.size()) - mean.square()).sqrt().mean();
    };
    const auto improve = [&](const render::DetailSettings & settings) {
        for (int i = 0; i < 100 && !gpu.hasDetail(*photo, settings); ++i)
            gpu.improveDetail(*photo, settings, nullptr);
        EXPECT_TRUE(gpu.hasDetail(*photo, settings));
    };
    const auto before = gpu.read(*photo, area);
    improve({1.0f, 1.0f, 1.0f});
    EXPECT_LT(deviation(gpu.read(*photo, area)), 0.5f * deviation(before));
    improve({});
    EXPECT_TRUE(gpu.read(*photo, area) == before);
}

TEST(GpuDetail, RemovesCoarseNoiseOfAPhotoWithoutAMosaicAndCanBeTakenBack)
{
    const model::Size size{1100, 600}; // two tiles
    std::mt19937 random(3);
    std::normal_distribution<float> normal;
    model::PhotoInfo info = testInfo(size.width, size.height);
    info.sensor.mosaic.pattern = color::MosaicInfo::PATTERN_LINEAR;
    info.sensor.linearization.black_level = 0.0f;
    info.sensor.linearization.white_level = 65535.0f;
    std::vector<uint16_t> values(size_t(size.width) * size.height * 3);
    for (int32_t y = 0; y < size.height; y += 2)
        for (int32_t x = 0; x < size.width; x += 2)
            for (size_t channel = 0; channel < 3; ++channel)
            {
                const uint16_t value = uint16_t((0.2f + 0.015f * normal(random)) * 65535.0f);
                for (const int32_t place : {0, 1, size.width, size.width + 1})
                    values[(size_t(y) * size.width + x + place) * 3 + channel] = value;
            }
    const auto bytes = std::as_bytes(std::span(values));
    render::NapalmGpu gpu(NO_CACHE);
    const auto photo = gpu.load(info, bytes, true);
    const render::PixelRect area{0, 0, size.width, size.height};
    const auto improve = [&](const render::DetailSettings & settings) {
        for (int i = 0; i < 100 && !gpu.hasDetail(*photo, settings); ++i)
            gpu.improveDetail(*photo, settings, nullptr);
        EXPECT_TRUE(gpu.hasDetail(*photo, settings));
    };
    const auto statistics = [&](const std::vector<Eigen::Vector3f> & colours) {
        double sum = 0.0, difference = 0.0;
        for (const Eigen::Vector3f & colour : colours)
        {
            sum += colour.mean();
            difference += std::pow(colour.x() - colour.y(), 2.0);
        }
        return std::pair(sum / double(colours.size()), std::sqrt(difference / double(colours.size())));
    };
    const auto before = gpu.read(*photo, area);
    improve({1.0f, 1.0f, 1.0f, true});
    const auto [mean_before, colour_before] = statistics(before);
    const auto [mean, colour] = statistics(gpu.read(*photo, area));
    EXPECT_NEAR(mean, mean_before, 0.002);
    EXPECT_LT(colour, 0.3 * colour_before);
    improve({.highlights = true});
    EXPECT_TRUE(gpu.read(*photo, area) == before);
}

TEST(GpuDetail, TwoResultsAreTheSameAsEachAlone)
{
    const model::PhotoInfo info = testInfo(SENSOR.width, SENSOR.height);
    const std::vector<std::byte> samples = noise(SENSOR, 1);
    const render::PixelRect area{0, 0, SENSOR.width, SENSOR.height};
    const render::DetailSettings edited{1.0f, 1.0f, 1.5f}, before{0.5f, 1.0f, 0.0f, true};
    const auto improve = [](render::Gpu & gpu, render::GpuPhoto & photo, const render::DetailSettings & settings,
                            const render::DetailSettings * other) {
        int steps = 0;
        for (; steps < 100 && !gpu.hasDetail(photo, settings); ++steps)
            gpu.improveDetail(photo, settings, other);
        gpu.chooseDetail(photo, settings, other);
        return steps;
    };
    for (const uint64_t memory : {uint64_t(4) << 30, uint64_t(100) << 20})
    {
        render::NapalmGpu gpu(NO_CACHE, {}, memory);
        const auto alone = gpu.load(info, samples, false), photo = gpu.load(info, samples, false);
        improve(gpu, *alone, edited, nullptr);
        const auto edited_colours = gpu.read(*alone, area);
        improve(gpu, *alone, before, nullptr);
        const auto before_colours = gpu.read(*alone, area);
        EXPECT_FALSE(gpu.hasTwoDetails(*alone));

        improve(gpu, *photo, edited, &before);
        improve(gpu, *photo, before, &edited);
        const bool has_room = memory > uint64_t(1) << 30;
        EXPECT_EQ(gpu.hasTwoDetails(*photo), has_room);
        EXPECT_TRUE(gpu.read(*photo, area) == before_colours);
        EXPECT_EQ(improve(gpu, *photo, edited, &before) == 0, has_room);
        EXPECT_TRUE(gpu.read(*photo, area) == edited_colours);
        EXPECT_EQ(improve(gpu, *photo, before, &edited) == 0, has_room);
        EXPECT_TRUE(gpu.read(*photo, area) == before_colours);
        const render::DetailSettings next{1.0f, 1.0f, 0.5f};
        improve(gpu, *photo, next, &before);
        EXPECT_EQ(gpu.hasDetail(*photo, before), has_room) << "a new edit replaces only the edited side";
        const render::DetailSettings sharpened{1.0f, 1.0f, 0.8f};
        EXPECT_EQ(improve(gpu, *photo, sharpened, &before) == 1, has_room);
        improve(gpu, *alone, sharpened, nullptr);
        EXPECT_TRUE(gpu.read(*photo, area) == gpu.read(*alone, area));
        EXPECT_EQ(improve(gpu, *photo, before, &sharpened) == 0, has_room);
        EXPECT_TRUE(gpu.read(*photo, area) == before_colours);
        improve(gpu, *photo, next, &before);
        gpu.dropOtherDetail(*photo);
        EXPECT_FALSE(gpu.hasDetail(*photo, before));
        EXPECT_TRUE(gpu.hasDetail(*photo, next));
    }
}

TEST(GpuDetail, SharpeningAloneGivesTheSamePicture)
{
    const model::Size size{1100, 300}; // two tiles
    const model::PhotoInfo info = testInfo(size.width, size.height);
    const std::vector<std::byte> samples = noise(size, 1);
    const auto improve = [](render::Gpu & gpu, render::GpuPhoto & photo, const render::DetailSettings & settings) {
        int steps = 0;
        for (; steps < 100 && !gpu.hasDetail(photo, settings); ++steps)
            gpu.improveDetail(photo, settings, nullptr);
        return steps;
    };
    for (const uint64_t memory : {uint64_t(4) << 30, uint64_t(100) << 20})
        for (const bool highlights : {false, true})
        {
            const auto with = [&](float sharpening) { return render::DetailSettings{0.7f, 0.6f, sharpening, highlights}; };
            render::NapalmGpu gpu(NO_CACHE, {}, memory);
            const auto photo = gpu.load(info, samples, highlights);
            improve(gpu, *photo, with(1.0f));
            EXPECT_EQ(gpu.keptBytes(*photo), 0u) << "only a change of the sharpening needs it";
            improve(gpu, *photo, with(1.1f));
            const bool has_room = memory > uint64_t(1) << 30;
            for (const float sharpening : {0.0f, 2.0f, 0.4f})
            {
                EXPECT_EQ(gpu.canSharpen(*photo, with(sharpening)), has_room);
                EXPECT_EQ(improve(gpu, *photo, with(sharpening)) == 1, has_room);
                const auto alone = gpu.load(info, samples, highlights);
                improve(gpu, *alone, with(sharpening));
                const render::PixelRect area{0, 0, size.width, size.height};
                EXPECT_TRUE(gpu.read(*photo, area) == gpu.read(*alone, area)) << sharpening;
            }
            improve(gpu, *photo, {0.2f, 0.6f, 0.4f, highlights});
            EXPECT_EQ(gpu.keptBytes(*photo), 0u);
        }
}

TEST(GpuDetail, FringesOfTheLensAreGoneBeforeTheDemosaic)
{
    const model::Size size{256, 256};
    model::PhotoInfo info = testInfo(size.width, size.height);
    const double shift = 1.3;
    info.lens.fringes = color::Fringes{.unit = 128.0, .red_offset = {shift, 0.0}};
    std::vector<uint16_t> values;
    for (int32_t y = 0; y < size.height; ++y)
        for (int32_t x = 0; x < size.width; ++x)
        {
            const bool is_red = color::colourAt(info.sensor.mosaic, x, y) == 0;
            values.push_back(uint16_t(6000.0 + 3000.0 * std::sin((x - (is_red ? shift : 0.0)) * 0.7)));
        }
    render::NapalmGpu gpu(NO_CACHE);
    const auto photo = gpu.load(info, std::as_bytes(std::span(values)), false);
    const auto strayColour = [&](bool fringes) {
        const render::DetailSettings settings{.colour = 1.0f, .fringes = fringes};
        for (int steps = 0; steps < 100 && !gpu.hasDetail(*photo, settings); ++steps)
            gpu.improveDetail(*photo, settings, nullptr);
        EXPECT_TRUE(gpu.hasDetail(*photo, settings));
        double sum = 0.0;
        for (const Eigen::Vector3f & colour : gpu.read(*photo, {32, 32, 192, 192}))
            sum += std::abs(colour.x() - colour.y());
        return sum;
    };
    EXPECT_LT(strayColour(true), 0.25 * strayColour(false));
}

TEST(GpuReduction, AveragesTheClippedPixels)
{
    const model::Size size{96, 48};
    std::mt19937 random(3);
    std::vector<uint16_t> colours(size_t(size.width) * size.height * 4);
    for (size_t i = 0; i < colours.size(); ++i)
        colours[i] = i % 4 == 3 ? 65535 : uint16_t(8192 + random() % 57344); // more saturated ones are changed

    std::vector<float> result;
    render::NapalmGpu gpu(NO_CACHE, [&](render::Stage stage, const napalm::Img & image, int32_t) {
        if (stage != render::Stage::Colour)
            return;
        result.resize(size_t(image.img_size.x) * image.img_size.y * 4);
        image.read(result.data());
    });
    const auto photo = gpu.loadDemosaiced(size, colours);

    for (const color::Orientation orientation : {color::Orientation::Normal, color::Orientation::Rotate90})
    {
        for (const int32_t scale : {1, 2, 4, 8})
        {
            for (const std::array<float, 3> white : {std::array{0.5f, 1.0f, 0.7f}, std::array{1.0f, 0.6f, 0.2f}})
            {
                const bool turned = orientation != color::Orientation::Normal;
                const model::Size output = turned ? model::Size{size.height / scale, size.width / scale}
                                                 : model::Size{size.width / scale, size.height / scale};
                model::PhotoInfo info = testInfo(size.width, size.height);
                info.orientation = orientation;
                render::RenderSetup setup = render::prepareRender(request(PHOTO, output), info);
                setup.camera_white = white;
                setup.camera_to_pro_photo = {1, 0, 0, 0, 1, 0, 0, 0, 1};
                setup.blown = 1.0f;
                setup.black = 0.0f;
                renderInStrips(gpu, *photo, setup, output.height);

                float worst = 0.0f;
                for (int32_t y = 0; y < output.height; ++y)
                {
                    for (int32_t x = 0; x < output.width; ++x)
                    {
                        const int32_t left = turned ? y : x, top = turned ? output.width - 1 - x : y;
                        for (size_t channel = 0; channel < 3; ++channel)
                        {
                            float sum = 0.0f;
                            for (int32_t i = 0; i < scale * scale; ++i)
                            {
                                const size_t pixel = size_t(top * scale + i / scale) * size.width + left * scale + i % scale;
                                sum += std::min(colours[pixel * 4 + channel] / 65535.0f, white[channel]);
                            }
                            const float value = result[(size_t(y) * output.width + x) * 4 + channel];
                            worst = std::max(worst, std::abs(value - sum / float(scale * scale)));
                        }
                    }
                }
                EXPECT_LT(worst, 1e-4f) << "scale " << scale << (turned ? ", turned" : "");
            }
        }
    }
}

TEST(GpuReduction, IsCentredWhenTurnedByAnyAngle)
{
    const model::Size size{128, 128}, output{16, 16};
    std::vector<uint16_t> colours;
    for (int32_t y = 0; y < size.height; ++y)
        for (int32_t x = 0; x < size.width; ++x)
            colours.insert(colours.end(), {uint16_t(x * 500 + 250), uint16_t(y * 500 + 250), 30000, 65535});

    std::vector<float> result(size_t(output.width) * output.height * 4);
    render::NapalmGpu gpu(NO_CACHE, [&](render::Stage stage, const napalm::Img & image, int32_t) {
        if (stage == render::Stage::Colour)
            image.read(result.data());
    });
    const auto photo = gpu.loadDemosaiced(size, colours);
    render::RenderSetup setup = render::prepareRender(request(PHOTO, output), testInfo(size.width, size.height));
    setup.camera_white = {1.0f, 1.0f, 1.0f};
    setup.camera_to_pro_photo = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    setup.blown = 1.0f;
    setup.black = 0.0f;
    for (const float angle : {0.1f, 0.8f, 2.0f, 4.0f})
    {
        for (const int32_t halvings : {0, 1})
        {
            const Eigen::Affine2f turn = Eigen::Translation2f(64.0f, 64.0f) * Eigen::Rotation2Df(angle) *
                Eigen::Scaling(2.7f * float(1 << halvings)) * Eigen::Translation2f(-8.0f, -8.0f);
            const auto & m = turn.matrix();
            setup.output_to_sensor = {m(0, 0), m(0, 1), m(0, 2), m(1, 0), m(1, 1), m(1, 2), 0, 0, 1};
            setup.halvings = halvings;
            renderInStrips(gpu, *photo, setup, output.height);
            float worst = 0.0f;
            for (int32_t y = 0; y < output.height; ++y)
            {
                for (int32_t x = 0; x < output.width; ++x)
                {
                    const Eigen::Vector2f place = turn * Eigen::Vector2f(x + 0.5f, y + 0.5f);
                    if (place.minCoeff() < 10.0f || place.maxCoeff() > 118.0f)
                        continue;
                    const float * colour = &result[(size_t(y) * output.width + x) * 4];
                    worst = std::max({worst, std::abs(colour[0] * 65535.0f / 500.0f - place.x()),
                        std::abs(colour[1] * 65535.0f / 500.0f - place.y())});
                }
            }
            EXPECT_LT(worst, 0.15f) << "angle " << angle << ", halvings " << halvings;
        }
    }
}

TEST(GpuGeometry, EveryPixelComesFromItsPlaceOnTheSensor)
{
    const model::Size size{128, 96};
    std::vector<uint16_t> colours;
    for (int32_t y = 0; y < size.height; ++y)
        for (int32_t x = 0; x < size.width; ++x)
            colours.insert(colours.end(), {uint16_t(x * 500 + 250), uint16_t(y * 500 + 250), 30000, 65535});
    std::vector<float> result;
    render::NapalmGpu gpu(NO_CACHE, [&](render::Stage stage, const napalm::Img & image, int32_t) {
        if (stage != render::Stage::Colour)
            return;
        result.resize(size_t(image.img_size.x) * image.img_size.y * 4);
        image.read(result.data());
    });
    const auto photo = gpu.loadDemosaiced(size, colours);
    model::PhotoInfo info = testInfo(size.width, size.height);
    info.orientation = color::Orientation::Rotate90;

    const auto halvings = [&](const color::Framing & framing, int32_t longest_side) {
        auto state = std::make_shared<model::EditState>();
        state->framing = framing;
        const color::Geometry geometry = model::geometryOf(info, *state);
        const Eigen::Vector2f image = geometry.imageSize().cast<float>();
        const Eigen::Vector2i output = (image * std::min(1.0f, float(longest_side) / image.maxCoeff())).cast<int>();
        auto framed = request(PHOTO, {output.x(), output.y()});
        framed.state = state;
        render::RenderSetup setup = render::prepareRender(framed, info);
        setup.camera_white = {1.0f, 1.0f, 1.0f};
        setup.camera_to_pro_photo = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        setup.blown = 1.0f;
        setup.black = 0.0f;
        renderInStrips(gpu, *photo, setup, output.y());
        float worst = 0.0f;
        for (int32_t y = 0; y < output.y(); ++y)
        {
            for (int32_t x = 0; x < output.x(); ++x)
            {
                const Eigen::Vector2f place = geometry.imageToSensor({(x + 0.5f) / output.x(), (y + 0.5f) / output.y()});
                const float * colour = &result[(size_t(y) * output.x() + x) * 4];
                worst = std::max({worst, std::abs(colour[0] * 65535.0f / 500.0f - place.x() * size.width),
                    std::abs(colour[1] * 65535.0f / 500.0f - place.y() * size.height)});
            }
        }
        const float pixel = std::max(image.x() / float(output.x()), image.y() / float(output.y()));
        EXPECT_LT(worst, 0.06f * std::max(pixel, 2.0f)) << framing.angle << " " << framing.turn << " " << longest_side;
        return setup.halvings;
    };
    for (const int32_t turn : {0, 90, 180, 270})
        for (const float angle : {0.0f, 12.0f, -40.0f})
            for (const int32_t longest_side : {1000, 40, 12})
                halvings({{0.05f, 0.3f, 0.6f, 0.65f}, angle, turn}, longest_side);
    EXPECT_EQ(halvings({}, 16), 2);
    EXPECT_EQ(halvings({{0.25f, 0.25f, 0.5f, 0.5f}, 0.0f, 0}, 16), 1);
    EXPECT_EQ(halvings({{0.25f, 0.25f, 0.5f, 0.5f}, 10.0f, 90}, 64), 0);
}

TEST(GpuGeometry, TheLensMovesEachColourToItsPlaceOnTheSensor)
{
    const model::Size size{128, 96};
    std::vector<uint16_t> colours;
    for (int32_t y = 0; y < size.height; ++y)
        for (int32_t x = 0; x < size.width; ++x)
            colours.insert(colours.end(), {uint16_t(x * 500 + 250), uint16_t(y * 500 + 250), uint16_t(x * 500 + 250), 65535});
    std::vector<float> result;
    render::NapalmGpu gpu(NO_CACHE, [&](render::Stage stage, const napalm::Img & image, int32_t) {
        if (stage != render::Stage::Colour)
            return;
        result.resize(size_t(image.img_size.x) * image.img_size.y * 4);
        image.read(result.data());
    });
    const auto photo = gpu.loadDemosaiced(size, colours);
    const color::Fringes fringes{.centre = {0.45, 0.55}, .unit = 48.0, .red = {{1.01, 0.0, 0.02}},
        .blue = {{0.99, 0.01}}, .red_offset = {0.4, -0.3}, .blue_offset = {-0.5, 0.2}};
    const color::Distortion distortion{.centre = {0.5, 0.45}, .unit = 48.0, .scale = {{1.0, -0.03, 0.01}}};
    for (const model::Size output : {size, model::Size{64, 48}})
    {
        render::RenderSetup setup = render::prepareRender(request(PHOTO, output), testInfo(size.width, size.height));
        setup.distortion = distortion;
        setup.fringes = fringes;
        setup.camera_white = {1.0f, 1.0f, 1.0f};
        setup.camera_to_pro_photo = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        setup.blown = 1.0f;
        setup.black = 0.0f;
        renderInStrips(gpu, *photo, setup, output.height);
        float worst = 0.0f;
        for (int32_t y = 8; y < output.height - 8; ++y)
            for (int32_t x = 8; x < output.width - 8; ++x)
            {
                const Eigen::Vector2d sensor(size.width, size.height);
                const Eigen::Vector2d green = distortion.toSensor(
                    {(x + 0.5) * size.width / output.width, (y + 0.5) * size.height / output.height}, sensor);
                const Eigen::Vector2d centre = fringes.centre.cwiseProduct(sensor);
                const double distance = (green - centre).norm() / fringes.unit;
                const Eigen::Vector2d red = centre + (green - centre) * fringes.red.at(distance) + fringes.red_offset;
                const Eigen::Vector2d blue = centre + (green - centre) * fringes.blue.at(distance) + fringes.blue_offset;
                const float * colour = &result[(size_t(y) * output.width + x) * 4];
                worst = std::max({worst, std::abs(colour[0] * 65535.0f / 500.0f - float(red.x())),
                    std::abs(colour[1] * 65535.0f / 500.0f - float(green.y())),
                    std::abs(colour[2] * 65535.0f / 500.0f - float(blue.x()))});
            }
        EXPECT_LT(worst, 0.06f) << output.width;
    }
}

TEST(GpuGeometry, DarkCornersGetTheirLightBackAndWhiteStaysWhite)
{
    const model::Size size{128, 96};
    const color::Vignetting vignetting{.centre = {0.5, 0.45}, .unit = 80.0, .light = {{1.0, 0.0, -0.4, 0.0, -0.1}}};
    const Eigen::Vector2d middle = vignetting.centre.cwiseProduct(Eigen::Vector2d(size.width, size.height));
    std::vector<uint16_t> colours;
    for (int32_t y = 0; y < size.height; ++y)
        for (int32_t x = 0; x < size.width; ++x)
        {
            const double light = vignetting.light.at((Eigen::Vector2d(x + 0.5, y + 0.5) - middle).norm() / vignetting.unit);
            for (const double value : {0.4 * light, 0.3 * light, 0.2 * light, 1.0})
                colours.push_back(uint16_t(std::lround(y < 48 ? 65535.0 * value : 65535.0)));
        }
    std::vector<float> result;
    render::NapalmGpu gpu(NO_CACHE, [&](render::Stage stage, const napalm::Img & image, int32_t) {
        if (stage != render::Stage::Colour)
            return;
        result.resize(size_t(image.img_size.x) * image.img_size.y * 4);
        image.read(result.data());
    });
    const auto photo = gpu.loadDemosaiced(size, colours);
    for (const bool keeps_hue : {false, true})
        for (const model::Size output : {size, model::Size{64, 48}, model::Size{32, 24}})
        {
            render::RenderSetup setup = render::prepareRender(request(PHOTO, output), testInfo(size.width, size.height));
            setup.vignetting = vignetting;
            setup.keeps_hue = keeps_hue;
            setup.camera_white = {1.0f, 1.0f, 1.0f};
            setup.camera_to_pro_photo = {1, 0, 0, 0, 1, 0, 0, 0, 1};
            setup.blown = 1.0f;
            setup.black = 0.0f;
            renderInStrips(gpu, *photo, setup, output.height);
            const std::array<float, 3> usual{0.4f, 0.3f, 0.2f};
            float worst = 0.0f;
            for (int32_t y = 0; y < output.height; ++y)
                for (int32_t x = 0; x < output.width; ++x)
                    for (size_t i = 0; i < 3; ++i)
                        worst = std::max(worst, std::abs(result[(size_t(y) * output.width + x) * 4 + i] - (y < output.height / 2 ? usual[i] : 1.0f)));
            EXPECT_LT(worst, 1e-3f) << output.width;
        }
}

TEST(GpuGeometry, AGainMapBrightensEachColourAtItsPlace)
{
    const model::Size size{128, 96};
    std::vector<uint16_t> colours;
    for (int32_t i = 0; i < size.width * size.height; ++i)
        colours.insert(colours.end(), {13107, 13107, 6554, 65535});
    std::vector<float> result;
    render::NapalmGpu gpu(NO_CACHE, [&](render::Stage stage, const napalm::Img & image, int32_t) {
        if (stage != render::Stage::Colour)
            return;
        result.resize(size_t(image.img_size.x) * image.img_size.y * 4);
        image.read(result.data());
    });
    const auto photo = gpu.loadDemosaiced(size, colours);
    const color::GainMap gains{.grid = {3, 2, {0.0, 0.0}, {0.5, 1.0}},
        .gains = {{2, 2, 2}, {1, 1, 1}, {1, 1, 1}, {1, 1, 1}, {1, 1, 1}, {1.5f, 1, 3}}};
    for (const model::Size output : {size, model::Size{32, 24}})
    {
        render::RenderSetup setup = render::prepareRender(request(PHOTO, output), testInfo(size.width, size.height));
        setup.gains = gains;
        setup.camera_white = {1.0f, 1.0f, 1.0f};
        setup.camera_to_pro_photo = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        setup.blown = 1.0f;
        setup.black = 0.0f;
        renderInStrips(gpu, *photo, setup, output.height);
        float worst = 0.0f;
        for (int32_t y = 0; y < output.height; ++y)
            for (int32_t x = 0; x < output.width; ++x)
            {
                const Eigen::Array3f gain = gains.at({(x + 0.5) / output.width, (y + 0.5) / output.height});
                for (int32_t i = 0; i < 3; ++i)
                    worst = std::max(worst, std::abs(result[(size_t(y) * output.width + x) * 4 + i] - gain[i] * (i == 2 ? 0.1f : 0.2f)));
            }
        EXPECT_LT(worst, 1e-3f) << output.width;
        EXPECT_NEAR(result[0], 0.4f, 0.02f);
    }
}

TEST(GpuGeometry, AGainTableBrightensByPlaceAndBrightness)
{
    const model::Size size{128, 96};
    std::vector<uint16_t> colours;
    for (int32_t i = 0; i < size.width * size.height; ++i)
        colours.insert(colours.end(), {6554, 13107, 3277, 65535});
    std::vector<float> result;
    render::NapalmGpu gpu(NO_CACHE, [&](render::Stage stage, const napalm::Img & image, int32_t) {
        if (stage != render::Stage::Colour)
            return;
        result.resize(size_t(image.img_size.x) * image.img_size.y * 4);
        image.read(result.data());
    });
    const auto photo = gpu.loadDemosaiced(size, colours);
    render::RenderSetup setup = render::prepareRender(request(PHOTO, size), testInfo(size.width, size.height));
    setup.gain_table = std::make_shared<color::GainTable>(color::GainTable{.grid = {2, 1, {0.0, 0.0}, {1.0, 1.0}}, .levels = 2,
        .weights = {0.0f, 1.0f, 0.0f, 0.0f, 0.25f}, .gamma = 1.0f, .gains = {1.0f, 3.0f, 1.0f, 1.0f}});
    setup.camera_white = {1.0f, 1.0f, 1.0f};
    setup.camera_to_pro_photo = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    setup.blown = 1.0f;
    setup.black = 0.0f;
    renderInStrips(gpu, *photo, setup, size.height);
    for (const int32_t x : {0, 64, 127})
    {
        const float gain = 2.0f - (x + 0.5f) / float(size.width);
        EXPECT_NEAR(result[size_t(x) * 4], 0.1f * gain, 1e-3f) << x;
        EXPECT_NEAR(result[size_t(x) * 4 + 1], 0.2f * gain, 1e-3f) << x;
    }
}

class GpuLight : public ::testing::Test
{
protected:
    using Edit = std::function<void(model::EditState &)>;

    static render::RenderSetup setupOf(const Edit & edit, model::Size size, const model::Rect & region = {}, model::Size sensor = SENSOR)
    {
        auto wanted = fullRequest(PHOTO, size, Priority::Export, OutputFormat::Rgb16);
        auto state = std::make_shared<model::EditState>(*wanted.state);
        edit(*state);
        wanted.state = state;
        wanted.region = region;
        return render::prepareRender(wanted, testInfo(sensor.width, sensor.height));
    }
    static void recover(model::EditState & state)
    {
        state.tone.shadows = 100.0f;
        state.tone.highlights = -100.0f;
    }
    std::vector<uint16_t> draw(const render::GpuPhoto & photo, const render::RenderSetup & setup)
    {
        const std::vector<std::byte> pixels = renderInStrips(gpu, photo, setup, setup.output_size.height).pixels;
        std::vector<uint16_t> values(pixels.size() / 2);
        std::memcpy(values.data(), pixels.data(), pixels.size());
        return values;
    }
    /// What becomes of a grey ramp from black to white, without a profile and its curve.
    std::vector<uint16_t> ramp(const Edit & edit)
    {
        const model::Size size{1024, 16};
        std::vector<uint16_t> colours;
        for (int32_t y = 0; y < size.height; ++y)
            for (int32_t x = 0; x < size.width; ++x)
                colours.insert(colours.end(), 4, uint16_t(x * 65535 / (size.width - 1)));
        std::vector<uint16_t> values = draw(*gpu.loadDemosaiced(size, colours), withoutProfile(setupOf(edit, size, {}, size)));
        std::vector<uint16_t> row(size_t(size.width));
        for (size_t x = 0; x < row.size(); ++x)
            row[x] = values[x * 3 + 1];
        return row;
    }
    static render::RenderSetup withoutProfile(render::RenderSetup setup)
    {
        setup.hue_sat_map = setup.look_table = std::nullopt;
        setup.camera_white = {1.0f, 1.0f, 1.0f};
        setup.camera_to_pro_photo = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        setup.blown = 1.0f;
        setup.black = 0.0f;
        setup.tone_curve.resize(4097);
        for (size_t i = 0; i < setup.tone_curve.size(); ++i)
            setup.tone_curve[i] = float(i) / 4096.0f;
        return setup;
    }

    render::NapalmGpu gpu{NO_CACHE};
};

float fromSrgb(uint16_t value)
{
    const float x = float(value) / 65535.0f;
    return x <= 0.04045f ? x / 12.92f : std::pow((x + 0.055f) / 1.055f, 2.4f);
}

TEST_F(GpuLight, ExposureIsAFactorWithAndWithoutALook)
{
    const model::Size size{1024, 16};
    std::vector<uint16_t> colours;
    for (int32_t y = 0; y < size.height; ++y)
        for (int32_t x = 0; x < size.width; ++x)
            colours.insert(colours.end(), {uint16_t(x * 64), uint16_t(x * 64), uint16_t(x * 64), 65535});
    const auto photo = gpu.loadDemosaiced(size, colours);
    for (const bool has_look : {false, true})
        for (const float black : {0.0f, 0.005f, 0.05f})
            for (const float exposure : {1.0f, 0.0f, -1.0f, -3.0f})
            {
                auto setup = withoutProfile(setupOf([](auto &) {}, size, {}, size));
                setup.blown = std::exp2(exposure);
                setup.black = black;
                if (has_look)
                {
                    setup.look_curve = setup.user_curve = setup.tone_curve;
                    setup.look_stage = {0.3f, 0.6f, 0.1f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
                }
                const std::vector<uint16_t> values = draw(*photo, setup);
                for (size_t x = 0; x < 1024; x += 7)
                {
                    const float expected = float(x) * 64.0f / 65535.0f * setup.blown;
                    if (expected < 1.5f * black || expected > 1.0f)
                        continue;
                    const float value = float(values[x * 3 + 1]) / 65535.0f;
                    const float shown = has_look ? value * value : fromSrgb(values[x * 3 + 1]);
                    ASSERT_NEAR(shown * (1.0f - black) + black, expected, 2e-4f) << x << ", exposure " << exposure << ", black " << black;
                }
            }
}

TEST_F(GpuLight, DarkenedAreasWithACutChannelBecomeNeutralWithoutRebuiltHighlights)
{
    const model::Size size{64, 16};
    const std::array<std::array<uint16_t, 4>, 4> blown{{{65535, 65535, 65535, 65535}, {24000, 65535, 65535, 65535}, {65535, 60000, 24000, 65535},
        {12000, 24000, 16000, 65535}}};
    std::vector<uint16_t> colours;
    for (int32_t i = 0; i < size.width * size.height; ++i)
        colours.insert(colours.end(), blown[size_t(i % size.width / 16)].begin(), blown[size_t(i % size.width / 16)].end());
    const auto photo = gpu.loadDemosaiced(size, colours);
    auto setup = withoutProfile(setupOf([](auto &) {}, size, {}, size));
    setup.camera_white = {0.5f, 1.0f, 0.7f};
    setup.camera_to_pro_photo = {2.0f, 0, 0, 0, 1.0f, 0, 0, 0, 1.0f / 0.7f};
    setup.pro_photo_to_output = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    setup.keeps_hue = false;
    setup.blown = 0.5f;
    const std::vector<uint16_t> values = draw(*photo, setup);
    const auto shown = [&](size_t part, size_t channel) { return fromSrgb(values[(size_t(size.width) * 8 + part * 16 + 8) * 3 + channel]); };
    for (size_t channel = 0; channel < 3; ++channel)
    {
        EXPECT_NEAR(shown(0, channel), 0.5f, 1e-3f);
        EXPECT_NEAR(shown(1, channel), 0.5f, 0.05f);
        EXPECT_NEAR(shown(2, channel), 0.5f, 0.05f);
    }
    EXPECT_NEAR(shown(3, 0), 12000.0f / 65535.0f, 1e-3f);
    EXPECT_NEAR(shown(3, 1), 12000.0f / 65535.0f, 1e-3f);
}

TEST_F(GpuLight, BlackMakesNoStepInTheChromaOfStrongColours)
{
    const model::Size size{1024, 16};
    const float black = 0.05f;
    for (const size_t strong : {0, 2})
    {
        const Eigen::Vector3f colour = Eigen::Vector3f::Constant(0.1f) + 0.9f * Eigen::Vector3f::Unit(int(strong));
        const float amount = colour.dot(Eigen::Vector3f(0.3717717f, 0.2840274f, 0.3442009f));
        std::vector<uint16_t> colours;
        const auto level = [&](int32_t x) { return black * (0.4f + 2.6f * float(x) / 1023.0f); };
        for (int32_t y = 0; y < size.height; ++y)
            for (int32_t x = 0; x < size.width; ++x)
            {
                for (const float value : colour)
                    colours.push_back(uint16_t(std::lround(value / amount * level(x) * 65535.0f)));
                colours.push_back(65535);
            }
        auto setup = withoutProfile(setupOf([](auto &) {}, size, {}, size));
        setup.black = black;
        setup.pro_photo_to_output = {1.0f, -1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, -1.0f, 1.0f};
        const std::vector<uint16_t> values = draw(*gpu.loadDemosaiced(size, colours), setup);
        float before = 0.0f;
        for (int32_t x = 0; x < size.width; ++x)
        {
            const float gain = fromSrgb(values[size_t(x) * 3 + strong]) * amount / (0.9f * level(x));
            EXPECT_GT(gain, before - 0.005f) << x;
            EXPECT_LT(gain, before + 0.02f) << x;
            if (level(x) > 1.5f * black)
                EXPECT_NEAR(gain, 1.0f / (1.0f - black), 0.003f) << x;
            before = gain;
        }
    }
}

TEST_F(GpuLight, NoiseAroundBlackKeepsItsMeanInSmallPictures)
{
    const model::Size size{512, 512};
    std::mt19937 random(3);
    std::normal_distribution<float> values(530.0f, 100.0f);
    const auto samples = mosaic(size, [&](int32_t, int32_t) {
        return std::array{uint16_t(values(random)), uint16_t(values(random)), uint16_t(values(random))};
    });
    model::PhotoInfo info = testInfo(size.width, size.height);
    info.noise = model::SensorNoise{0.01f, float(std::pow(100.0 / 15488.0, 2.0))};
    const auto photo = gpu.load(info, samples, false);
    const auto mean = [&](model::Size output) {
        auto setup = withoutProfile(setupOf([](auto &) {}, output, {}, size));
        setup.black = -0.05f;
        double sum = 0.0;
        const std::vector<uint16_t> shown = draw(*photo, setup);
        for (const uint16_t value : shown)
            sum += fromSrgb(value);
        return sum / double(shown.size()) * 1.05 - 0.05;
    };
    const double expected = 18.0 / (16000.0 - 512.0);
    EXPECT_NEAR(mean(size), expected, 1e-4);
    EXPECT_NEAR(mean({128, 128}), expected, 1e-4);
}

TEST_F(GpuLight, StripsAndRegionsAreIdenticalToTheWholePicture)
{
    const auto photo = load(gpu, *testSource(), PHOTO);
    const render::RenderSetup setup = setupOf(recover, SENSOR);
    const Rendered whole = renderInStrips(gpu, *photo, setup, SENSOR.height);
    EXPECT_FALSE(whole.pixels == renderInStrips(gpu, *photo, setupOf([](auto &) {}, SENSOR), SENSOR.height).pixels);
    EXPECT_TRUE(renderInStrips(gpu, *photo, setup, 77).pixels == whole.pixels);

    const model::Size part{SENSOR.width / 2, SENSOR.height / 2};
    const Rendered region = renderInStrips(gpu, *photo, setupOf(recover, part, {0.25f, 0.25f, 0.5f, 0.5f}), part.height);
    const size_t row_bytes = size_t(part.width) * 6;
    for (int32_t y = 0; y < part.height; ++y)
        ASSERT_EQ(std::memcmp(&region.pixels[y * row_bytes], &whole.pixels[size_t(y + part.height / 2) * row_bytes * 2 + row_bytes / 2], row_bytes), 0) << y;
}

TEST_F(GpuLight, SmallPicturesLookLikeTheWholeOne)
{
    const std::vector<std::byte> smooth = mosaic(SENSOR, [](int32_t x, int32_t y) {
        const auto value = uint16_t(800 + 14000.0 * std::pow(0.5 + 0.5 * std::sin(x * 0.02) * std::cos(y * 0.025), 3.0));
        return std::array{value, value, value};
    });
    const auto photo = gpu.load(testInfo(SENSOR.width, SENSOR.height), smooth, false);
    const model::Size fitted{SENSOR.width / 4, SENSOR.height / 4};
    const std::vector<uint16_t> whole = draw(*photo, setupOf(recover, SENSOR)), reduced = draw(*photo, setupOf(recover, fitted));
    float worst = 0.0f;
    for (int32_t y = 2; y < fitted.height - 2; ++y)
        for (int32_t x = 2; x < fitted.width - 2; ++x)
        {
            float sum = 0.0f;
            for (int32_t i = 0; i < 16; ++i)
                sum += whole[(size_t(y * 4 + i / 4) * SENSOR.width + x * 4 + i % 4) * 3 + 1] / 16.0f;
            worst = std::max(worst, std::abs(sum - reduced[(size_t(y) * fitted.width + x) * 3 + 1]) / 65535.0f);
        }
    EXPECT_LT(worst, 0.01f);
}

TEST_F(GpuLight, BlackAndWhiteStayAndTheOppositeContrastIsTheInverse)
{
    const auto contrast = [&](float value) { return ramp([=](model::EditState & state) { state.tone.contrast = value; }); };
    const std::vector<uint16_t> plain = ramp([](model::EditState &) {}), strong = contrast(100.0f), weak = contrast(-100.0f);
    EXPECT_EQ(plain.back(), 65535);
    for (const auto & values : {strong, weak, ramp([](auto & state) { state.tone.shadows = 100.0f; }),
             ramp([](auto & state) { state.tone.shadows = -100.0f; }), ramp([](auto & state) { state.tone.highlights = 100.0f; }),
             ramp([](auto & state) { state.tone.highlights = -100.0f; })})
    {
        EXPECT_LE(values.front(), 1);
        EXPECT_GE(values.back(), 65535 - 40);
        EXPECT_TRUE(std::ranges::is_sorted(values));
        EXPECT_FALSE(values == plain);
    }
    for (size_t x = 100; x < plain.size(); ++x)
    {
        const size_t same = size_t(std::ranges::lower_bound(plain, strong[x]) - plain.begin());
        if (same >= plain.size() - 1)
            break;
        ASSERT_GE(weak[same] + 1, plain[x - 1]) << x;
        ASSERT_LE(weak[same - 1], plain[x] + 1) << x;
    }
}

TEST_F(GpuLight, WhitesMakeBlownAreasWhiteAgainAndChangeNothingElseAtExposure0)
{
    const auto shown = [&](float exposure, float whites) {
        const model::Size size{1024, 16};
        std::vector<uint16_t> colours;
        for (int32_t y = 0; y < size.height; ++y)
            for (int32_t x = 0; x < size.width; ++x)
                colours.insert(colours.end(), 4, uint16_t(x * 65535 / (size.width - 1)));
        auto setup = withoutProfile(setupOf([=](model::EditState & state) { state.tone.whites = whites; }, size, {}, size));
        setup.blown = std::exp2(exposure);
        return draw(*gpu.loadDemosaiced(size, colours), setup);
    };
    for (const float exposure : {-1.0f, -2.0f, -3.0f})
    {
        const std::vector<uint16_t> values = shown(exposure, 100.0f);
        EXPECT_GE(values[1023 * 3], 65500) << exposure;
        EXPECT_LT(values[900 * 3], 65000) << exposure;
        for (size_t x = 1; x < 1024; ++x)
            ASSERT_GE(values[x * 3], values[x * 3 - 3]) << exposure << ", " << x;
    }
    const std::vector<uint16_t> usual = shown(0.0f, 60.0f);
    for (size_t x = 0; x < 1024; ++x)
    {
        const float root = std::cbrt(float(x) / 1023.0f);
        const float expected = std::min(std::pow(root * (1.0f + 0.12f * root * root), 3.0f), 1.0f);
        ASSERT_NEAR(fromSrgb(usual[x * 3]), expected, 3e-4f) << x;
    }
}

TEST_F(GpuLight, SaturationClipsNoChannel)
{
    const model::Size size{64, 64};
    std::mt19937 random(5);
    std::vector<uint16_t> colours(size_t(size.width) * size.height * 4);
    for (size_t i = 0; i < colours.size(); ++i)
        colours[i] = i % 4 == 3 ? 65535 : uint16_t(random() >> 16);
    const auto photo = gpu.loadDemosaiced(size, colours);
    const auto draws = [&](float saturation, float vibrance) {
        return draw(*photo, withoutProfile(setupOf([=](model::EditState & state) {
            state.colour = {.vibrance = vibrance, .saturation = saturation};
        }, size, {}, size)));
    };
    const std::vector<uint16_t> plain = draws(0.0f, 0.0f), strong = draws(100.0f, 100.0f), grey = draws(-100.0f, 0.0f);
    size_t inside = 0;
    for (size_t i = 0; i < plain.size(); i += 3)
    {
        const auto [lowest, highest] = std::minmax({plain[i], plain[i + 1], plain[i + 2]});
        EXPECT_NEAR(grey[i], grey[i + 1], 8);
        EXPECT_NEAR(grey[i], grey[i + 2], 8);
        if (lowest < 2000 || highest > 65000)
            continue;
        ++inside;
        EXPECT_GT(std::min({strong[i], strong[i + 1], strong[i + 2]}), 0);
        EXPECT_LT(std::max({strong[i], strong[i + 1], strong[i + 2]}), 65535);
    }
    EXPECT_GT(inside, 100u);
}

TEST_F(GpuLight, BrightOrangeDoesNotTurnPink)
{
    const model::Size size{16, 16};
    std::vector<uint16_t> colours;
    for (int32_t i = 0; i < size.width * size.height; ++i)
        colours.insert(colours.end(), {40000, 20800, 4100, 65535});
    const auto photo = gpu.loadDemosaiced(size, colours);
    const auto drawn = [&](float brighter) {
        render::RenderSetup setup = withoutProfile(setupOf([](model::EditState & state) { state.detail.highlights = true; }, size, {}, size));
        setup.blown = brighter;
        const std::vector<uint16_t> picture = draw(*photo, setup);
        const size_t middle = (size_t(size.width) * (size.height / 2) + size.width / 2) * 3;
        return std::array<int, 3>{picture[middle], picture[middle + 1], picture[middle + 2]};
    };
    const std::array<int, 3> normal = drawn(1.0f), bright = drawn(1.5f);
    EXPECT_EQ(bright[0], 65535);
    EXPECT_GT(bright[1], normal[1]);
    EXPECT_LT(bright[2] - normal[2], (bright[1] - normal[1]) * 1.3) << normal[2] << " to " << bright[2];
}

TEST_F(GpuLight, SaturatedBlueLightIsNotBlackWithoutItsColour)
{
    const model::Size size{16, 16};
    std::vector<uint16_t> colours;
    for (int32_t i = 0; i < size.width * size.height; ++i)
        colours.insert(colours.end(), {1000, 3000, 40000, 65535});
    const auto photo = gpu.loadDemosaiced(size, colours);
    render::RenderSetup setup = withoutProfile(setupOf([](model::EditState & state) { state.colour.saturation = -100.0f; }, size, {}, size));
    setup.camera_to_pro_photo = {0.7f, 0.2f, 0.1f, 0.05f, 1.2f, -0.25f, 0.0f, 0.0f, 1.0f};
    const std::vector<uint16_t> picture = draw(*photo, setup);
    EXPECT_GT(picture[(size_t(size.width) * (size.height / 2) + size.width / 2) * 3 + 1], 1000);
}

TEST_F(GpuLight, EverySpaceHoldsTheColoursOfSrgbAndSomeMore)
{
    const std::array<Eigen::Vector3f, 6> inside{{{0.18f, 0.18f, 0.18f}, {1.0f, 1.0f, 1.0f}, {0.7f, 0.1f, 0.1f}, {0.1f, 0.5f, 0.15f}, {0.1f, 0.15f, 0.6f}, {0.8f, 0.7f, 0.3f}}};
    const Eigen::Vector3f green(-0.1f, 0.5f, -0.02f); // in linear sRGB, inside all other spaces
    const model::Size size{1024, 16};
    const Eigen::Matrix3f to_pro_photo = [&] {
        const auto setup = setupOf([](auto &) {}, size, {}, size);
        return Eigen::Matrix3f(Eigen::Map<const Eigen::Matrix<float, 3, 3, Eigen::RowMajor>>(setup.pro_photo_to_output.data()).inverse());
    }();
    std::vector<uint16_t> colours;
    for (int32_t i = 0; i < size.width * size.height; ++i)
    {
        const size_t place = size_t(i % size.width) * 7 / size_t(size.width);
        const Eigen::Vector3f colour = to_pro_photo * (place < 6 ? inside[place] : green);
        for (int k = 0; k < 3; ++k)
            colours.push_back(uint16_t(std::lround(std::clamp(colour[k], 0.0f, 1.0f) * 65535.0f)));
        colours.push_back(65535);
    }
    const auto photo = gpu.loadDemosaiced(size, colours);
    for (const auto & [has_look, brightness] : {std::pair(false, 1.0f), {true, 1.0f}, {true, 1.8f}})
    {
        std::vector<Eigen::Vector3d> srgb;
        for (const auto & [space, name] : color::OUTPUT_SPACE_NAMES)
        {
            auto setup = withoutProfile(setupOf([](auto &) {}, size, {}, size));
            setup.blown = brightness;
            if (has_look)
            {
                setup.look_curve = setup.user_curve = setup.tone_curve;
                setup.look_stage = {0.3f, 0.6f, 0.1f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
            }
            const double power = color::powerOf(space);
            if (space != color::OutputSpace::Srgb)
            {
                const Eigen::Matrix3f matrix = color::fromLinearSrgb(space).cast<float>();
                for (int k = 0; k < 9; ++k)
                    setup.output_space.push_back(matrix(k / 3, k % 3));
                setup.output_space.push_back(power == 0.0 ? 0.0f : float(1.0 / power));
            }
            const std::vector<uint16_t> values = draw(*photo, setup);
            for (size_t place = 0; place < 7; ++place)
            {
                const size_t pixel = (2 * place + 1) * size_t(size.width) / 14;
                Eigen::Vector3d linear;
                for (size_t k = 0; k < 3; ++k)
                    linear[Eigen::Index(k)] = power == 0.0 ? fromSrgb(values[pixel * 3 + k]) : std::pow(values[pixel * 3 + k] / 65535.0, power);
                if (place < 2)
                    EXPECT_TRUE(values[pixel * 3] == values[pixel * 3 + 1] && values[pixel * 3 + 1] == values[pixel * 3 + 2]) << name;
                const Eigen::Vector3d in_srgb = color::fromLinearSrgb(space).inverse() * linear;
                if (space == color::OutputSpace::Srgb)
                    srgb.push_back(in_srgb);
                else if (place < 6)
                    EXPECT_LT((in_srgb - srgb[place]).cwiseAbs().maxCoeff(), 2e-4) << name << ", colour " << place << ", look " << has_look << ", brightness " << brightness;
                else
                    EXPECT_LT(in_srgb[0], -0.05) << name << ", look " << has_look;
            }
        }
    }
}

TEST_F(GpuLight, HighlightsStartWithoutAJump)
{
    const auto source = testSource();
    for (const bool rebuilt : {false, true})
    {
        const auto photo = gpu.load(*source->readInfo(PHOTO), *source->readSensorData(PHOTO), rebuilt);
        const auto draws = [&](float highlights) {
            return draw(*photo, setupOf([=](model::EditState & state) {
                state.detail.highlights = rebuilt;
                state.tone.exposure = 2.0f;
                state.tone.highlights = highlights;
            }, SENSOR));
        };
        const std::vector<uint16_t> before = draws(0.0f);
        const std::vector<uint16_t> after = draws(-0.1f);
        int worst = 0;
        for (size_t i = 0; i < before.size(); ++i)
            worst = std::max(worst, std::abs(int(before[i]) - after[i]));
        EXPECT_GT(worst, 0) << rebuilt;
        EXPECT_LT(worst, 260) << rebuilt;
    }
}

TEST_F(GpuLight, ADarkPhotoWithMoreExposureGetsTheSameAreasAsABrightOne)
{
    const model::Size size{256, 256};
    const auto photoWith = [&](float share) {
        std::vector<uint16_t> colours;
        for (int32_t y = 0; y < size.height; ++y)
            for (int32_t x = 0; x < size.width; ++x)
            {
                const float light = (x < 128 ? 0.05f : 0.4f) * (1.0f + 0.5f * std::sin(float(x + y) * 0.2f));
                const uint16_t value = uint16_t(std::lround(light * share * 65535.0f));
                colours.insert(colours.end(), {value, value, value, 65535});
            }
        return gpu.loadDemosaiced(size, colours);
    };
    const auto drawWith = [&](const render::GpuPhoto & photo, float exposure) {
        const auto change = [&](model::EditState & state) {
            state.tone.exposure = exposure;
            state.tone.shadows = 80.0f;
        };
        render::RenderSetup setup = withoutProfile(setupOf(change, size, {}, size));
        setup.blown = std::exp2(exposure);
        return draw(photo, setup);
    };
    const auto bright = photoWith(1.0f), dark = photoWith(0.25f);
    const std::vector<uint16_t> expected = drawWith(*bright, 0.0f), found = drawWith(*dark, 2.0f);
    int largest = 0;
    for (size_t i = 0; i < expected.size(); ++i)
        largest = std::max(largest, std::abs(int(expected[i]) - int(found[i])));
    EXPECT_LT(largest, 100);
}

TEST_F(GpuLight, FollowsTheDetailOfThePhoto)
{
    const auto source = testSource();
    const auto drawn_before = load(gpu, *source, PHOTO), fresh = load(gpu, *source, PHOTO);
    const render::RenderSetup setup = setupOf(recover, SENSOR);
    const std::vector<uint16_t> noisy = draw(*drawn_before, setup);
    const render::DetailSettings settings{1.0f, 1.0f, 1.0f};
    for (const auto & photo : {drawn_before.get(), fresh.get()})
        for (int i = 0; i < 100 && !gpu.hasDetail(*photo, settings); ++i)
            gpu.improveDetail(*photo, settings, nullptr);
    const std::vector<uint16_t> clean = draw(*drawn_before, setup);
    EXPECT_FALSE(clean == noisy);
    EXPECT_TRUE(clean == draw(*fresh, setup));
}

class GpuSpots : public GpuLight
{
protected:
    /// A sky that gets darker to the right and below, with two dark places.
    static std::vector<std::byte> sky(bool with_dust)
    {
        std::mt19937 random(5);
        return mosaic(SENSOR, [&](int32_t x, int32_t y) {
            float light = 9000.0f - 6.0f * float(x) - 4.0f * float(y);
            for (const Eigen::Vector2f & dust : {Eigen::Vector2f(200, 150), {216, 150}, {2, 300}})
                light *= with_dust ? 1.0f - 0.3f * std::exp(-0.08f * (Eigen::Vector2f(float(x), float(y)) - dust).squaredNorm()) : 1.0f;
            const auto noisy = [&](float share) { return uint16_t(512.0f + light * share + float(random() % 60)); };
            return std::array{noisy(0.6f), noisy(1.0f), noisy(0.8f)};
        });
    }
    static model::Spot spot(float x, float y, float radius, float source_x, float source_y)
    {
        const float width = float(SENSOR.width), height = float(SENSOR.height);
        return {{x / width, y / height}, radius / width, {source_x / width, source_y / height}};
    }
    static render::RenderSetup setupWith(const model::Spots & spots, model::Size size = SENSOR, bool recovers = false)
    {
        return setupOf([&](model::EditState & state) {
            state.spots = spots;
            if (recovers)
                recover(state);
        }, size);
    }
    const model::Spots SPOTS{spot(200, 150, 9, 200, 190), spot(216, 150, 9, 240, 175), spot(2, 300, 9, 30, 310)};
};

TEST_F(GpuSpots, LookLikeTheirSurroundings)
{
    const auto info = testInfo(SENSOR.width, SENSOR.height);
    const auto dusty = gpu.load(info, sky(true), false), clean = gpu.load(info, sky(false), false);
    const std::vector<uint16_t> before = draw(*dusty, setupWith({})), wanted = draw(*clean, setupWith({})), repaired = draw(*dusty, setupWith(SPOTS));
    for (const model::Spot & spot : SPOTS)
    {
        double worst_before = 0.0, worst = 0.0;
        for (int32_t ring = 0; ring < 6; ++ring)
        {
            double sums[3] = {};
            int count = 0;
            for (int32_t y = 0; y < SENSOR.height; ++y)
                for (int32_t x = 0; x < SENSOR.width; ++x)
                    if (int32_t(std::hypot(x + 0.5f - spot.centre.x * SENSOR.width, y + 0.5f - spot.centre.y * SENSOR.height) / 3.0f) == ring)
                    {
                        const size_t i = (size_t(y) * SENSOR.width + x) * 3 + 1;
                        sums[0] += before[i], sums[1] += wanted[i], sums[2] += repaired[i];
                        ++count;
                    }
            worst_before = std::max(worst_before, std::abs(sums[0] - sums[1]) / count);
            worst = std::max(worst, std::abs(sums[2] - sums[1]) / count);
        }
        EXPECT_GT(worst_before, 2500.0);
        EXPECT_LT(worst, 250.0);
    }
    const size_t far_away = (size_t(400) * SENSOR.width + 500) * 3;
    EXPECT_TRUE(std::ranges::equal(std::span(before).subspan(far_away, 300), std::span(repaired).subspan(far_away, 300)));
    EXPECT_EQ(renderInStrips(gpu, *dusty, setupWith(SPOTS), 37).pixels, renderInStrips(gpu, *dusty, setupWith(SPOTS), SENSOR.height).pixels);
}

TEST_F(GpuSpots, OnlyTheListDecidesNotWhatWasThereBefore)
{
    const auto info = testInfo(SENSOR.width, SENSOR.height);
    const auto photo = gpu.load(info, sky(true), false);
    const model::Size reduced{SENSOR.width / 5, SENSOR.height / 5};
    const std::vector<uint16_t> untouched = draw(*photo, setupWith({})), untouched_reduced = draw(*photo, setupWith({}, reduced, true));
    model::Spots moved = SPOTS;
    moved[0] = spot(190, 146, 14, 240, 146);
    moved.push_back(spot(500, 400, 19, 440, 400));
    for (const model::Spots & spots : {SPOTS, moved, model::Spots{SPOTS[1]}, SPOTS})
    {
        const auto fresh = gpu.load(info, sky(true), false);
        EXPECT_EQ(draw(*photo, setupWith(spots, reduced, true)), draw(*fresh, setupWith(spots, reduced, true)));
        EXPECT_EQ(draw(*photo, setupWith(spots)), draw(*fresh, setupWith(spots)));
    }
    EXPECT_EQ(draw(*photo, setupWith({})), untouched);
    EXPECT_EQ(draw(*photo, setupWith({}, reduced, true)), untouched_reduced);
}

class GpuGradients : public GpuLight, public ::testing::WithParamInterface<std::tuple<bool, bool>>
{
protected:
    static constexpr model::LinearShape EVERYWHERE{{0.5f, 1.5f}, {0.5f, 2.0f}}, NOWHERE{{0.5f, -1.0f}, {0.5f, -0.5f}};

    static std::vector<model::LocalSettings> eachSetting()
    {
        return {{.exposure = -2.0f}, {.exposure = 2.0f}, {.contrast = 60.0f}, {.contrast = -60.0f}, {.highlights = -100.0f}, {.highlights = 60.0f},
            {.shadows = 80.0f}, {.shadows = -80.0f}, {.saturation = 70.0f}, {.saturation = -100.0f}};
    }
    static render::RenderSetup setup(const Edit & edit, model::Size size = SENSOR, const model::Rect & region = {})
    {
        const auto [repairs, has_look] = GetParam();
        render::RenderSetup result = setupOf([&](model::EditState & state) {
            state.detail.highlights = repairs;
            state.tone.exposure = 0.3f;
            edit(state);
        }, size, region);
        if (has_look)
        {
            result.look_curve = result.tone_curve;
            if (result.user_curve.empty())
                result.user_curve = setupOf([](model::EditState & state) { state.tone.contrast = 1.0f; }, size).user_curve;
            result.look_stage = {0.299f, 0.587f, 0.114f, 1.772f, 0.0f, 0.0f, 1.402f, 0.0f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f, 1.0f, 1.1f, 1.2f, 1.1f, 1.0f, 0.9f};
        }
        return result;
    }
    static render::RenderSetup withGradient(const model::LinearShape & shape, const model::LocalSettings & settings, model::Size size = SENSOR)
    {
        return setup([&](model::EditState & state) { state.local_adjustments = {{shape, settings}}; }, size);
    }
    static render::RenderSetup withGlobal(const model::LocalSettings & settings, model::Size size = SENSOR)
    {
        return setup([&](model::EditState & state) {
            state.tone.exposure += settings.exposure;
            state.tone.contrast += settings.contrast;
            state.tone.highlights += settings.highlights;
            state.tone.shadows += settings.shadows;
            state.colour.saturation += settings.saturation;
        }, size);
    }
    /// A sky that is blown in parts above noisy ground.
    std::unique_ptr<render::GpuPhoto> photoWithSky()
    {
        std::mt19937 random(3);
        const auto samples = mosaic(SENSOR, [&](int32_t x, int32_t y) {
            const float light = y < SENSOR.height / 2 ? 0.5f + 1.2f * float(x) / SENSOR.width : 0.002f + 0.3f * float(x) / SENSOR.width;
            const auto level = [&](float share) {
                return uint16_t(std::min(512.0f + light * share * 15488.0f + float(random() % 60), 16000.0f));
            };
            return std::array{level(0.55f), level(1.0f), level(0.8f)};
        });
        return gpu.load(testInfo(SENSOR.width, SENSOR.height), samples, std::get<0>(GetParam()));
    }
    static float largestDifference(const std::vector<uint16_t> & a, const std::vector<uint16_t> & b)
    {
        int largest = 0;
        for (size_t i = 0; i < a.size(); ++i)
            largest = std::max(largest, std::abs(int(a[i]) - int(b[i])));
        return float(largest) / 65535.0f;
    }
};

TEST_P(GpuGradients, OverTheWholePhotoAreTheSameAsTheGlobalSettings)
{
    const auto photo = photoWithSky();
    const std::vector<uint16_t> plain = draw(*photo, setup([](auto &) {}));
    for (const model::LocalSettings & settings : eachSetting())
    {
        SCOPED_TRACE(std::format("{} {} {} {} {}", settings.exposure, settings.contrast, settings.highlights, settings.shadows, settings.saturation));
        const std::vector<uint16_t> global = draw(*photo, withGlobal(settings));
        EXPECT_GT(largestDifference(global, plain), 0.02f);
        EXPECT_LE(largestDifference(draw(*photo, withGradient(EVERYWHERE, settings)), global), 0.002f);
        EXPECT_LE(largestDifference(draw(*photo, withGradient(NOWHERE, settings)), plain), 1.0f / 255.0f);
    }
    const model::LocalSettings darker{.exposure = -2.0f};
    const model::Size reduced{SENSOR.width / 4, SENSOR.height / 4};
    const std::vector<uint16_t> local = draw(*photo, withGradient(EVERYWHERE, darker, reduced)), global = draw(*photo, withGlobal(darker, reduced));
    double sum = 0.0;
    for (size_t i = 0; i < local.size(); ++i)
        sum += std::abs(int(local[i]) - int(global[i])) / 65535.0;
    EXPECT_LT(sum / double(local.size()), 0.002);
    (void)draw(*photo, withGradient(EVERYWHERE, darker, reduced));
    EXPECT_EQ(draw(*photo, withGlobal(darker, reduced)), global);
}

/// The areas of the base come from the global exposure, so with an exposure and shadows together it is only nearly the same.
TEST_P(GpuGradients, WithExposureAndShadowsAreNearlyTheSameAsTheGlobalSettings)
{
    const auto photo = photoWithSky();
    for (const float exposure : {-2.0f, 2.0f})
    {
        const model::LocalSettings settings{.exposure = exposure, .shadows = 10.0f};
        EXPECT_LE(largestDifference(draw(*photo, withGradient(EVERYWHERE, settings)), draw(*photo, withGlobal(settings))), 2.0f / 255.0f);
    }
}

TEST_P(GpuGradients, AreInTheSamePlaceInStripsAndRegions)
{
    const Edit edit = [](model::EditState & state) {
        state.local_adjustments = {{model::LinearShape{{0.3f, 0.2f}, {0.5f, 0.7f}}, {.exposure = -1.0f, .shadows = 30.0f}},
            {model::RadialShape{{0.5f, 0.4f}, 0.3f, 0.15f, 25.0f, 0.5f, true}, {.saturation = -50.0f}}};
    };
    const auto photo = photoWithSky();
    const Rendered whole = renderInStrips(gpu, *photo, setup(edit), SENSOR.height);
    EXPECT_TRUE(renderInStrips(gpu, *photo, setup(edit), 77).pixels == whole.pixels);
    const model::Size part{SENSOR.width / 2, SENSOR.height / 2};
    const std::vector<uint16_t> region = draw(*photo, setup(edit, part, {0.25f, 0.25f, 0.5f, 0.5f})), all = draw(*photo, setup(edit));
    int largest = 0;
    for (int32_t y = 0; y < part.height; ++y)
        for (int32_t x = 0; x < part.width * 3; ++x)
            largest = std::max(largest, std::abs(int(region[size_t(y) * part.width * 3 + x]) -
                int(all[size_t(y + part.height / 2) * SENSOR.width * 3 + part.width / 2 * 3 + x])));
    EXPECT_LE(largest, 65535 / 255);
}

INSTANTIATE_TEST_SUITE_P(RepairAndLook, GpuGradients, ::testing::Combine(::testing::Bool(), ::testing::Bool()));

TEST(GpuStatistics, CountEveryPixel)
{
    render::GpuRenderer renderer(testSource());
    auto plain = request(PHOTO, {640, 480});
    plain.format = OutputFormat::Rgb8;
    auto bright = plain;
    auto state = std::make_shared<model::EditState>();
    state->tone.exposure = 5.0f;
    bright.state = state;
    ImageAnswer usual, clipped;
    renderer.render(plain, usual.done());
    renderer.render(bright, clipped.done());
    ASSERT_TRUE(usual.succeeded());
    ASSERT_TRUE(clipped.succeeded());
    for (ImageAnswer * answer : {&usual, &clipped})
    {
        const model::Image & image = answer->get()->image;
        const auto & statistics = answer->get()->statistics;
        ASSERT_TRUE(statistics);
        uint32_t white = 0;
        for (size_t i = 0; i < image.pixels.size(); i += 3)
            white += std::max({image.pixels[i], image.pixels[i + 1], image.pixels[i + 2]}) == std::byte(255);
        EXPECT_NEAR(statistics->clipped_share * 640 * 480, white, 0.1);
        for (const auto & channel : statistics->histogram)
        {
            uint32_t sum = 0;
            for (const uint32_t count : channel)
                sum += count;
            EXPECT_EQ(sum, 640u * 480u);
        }
    }
    EXPECT_GT(usual.get()->statistics->clipped_share, 0.05f);
    EXPECT_LT(usual.get()->statistics->clipped_share, clipped.get()->statistics->clipped_share - 0.1f);
}

TEST(GpuProbe, ReturnsTheCameraColour)
{
    render::GpuRenderer renderer(testSource());
    const auto probe = [&](model::Point point, float radius) {
        ColourAnswer answer;
        renderer.probe(PATCHES, point, radius, answer.done());
        return answer.get().value();
    };
    const Eigen::Vector3f left(0.5f, 0.25f, 0.125f), right(0.125f, 0.5f, 1.0f);
    EXPECT_LT((probe({0.25f, 0.5f}, 0.05f) - left).norm(), 1e-3f);
    EXPECT_LT((probe({0.75f, 0.5f}, 0.05f) - right).norm(), 1e-3f);
    EXPECT_LT((probe({0.25f, 0.5f}, 0.0f) - left).norm(), 1e-3f);
    const Eigen::Vector3f both = probe({0.5f, 0.5f}, 0.2f);
    EXPECT_LT((both - (left + right) / 2.0f).norm(), 0.01f);
    for (const model::Point corner : {model::Point{0, 0}, {0, 1}})
        EXPECT_LT((probe(corner, 0.05f) - left).norm(), 0.05f) << corner.y;
    for (const model::Point corner : {model::Point{1, 0}, {1, 1}})
        EXPECT_LT((probe(corner, 0.05f) - right).norm(), 0.05f) << corner.y;
}

TEST(GpuFailure, IsRepairedWithTheSameImage)
{
    const auto source = testSource();
    const auto full = fullRequest(PHOTO, {3000, 2000}, Priority::Export, OutputFormat::Rgb8);
    ImageAnswer expected, repaired;
    render::GpuRenderer renderer(source);
    renderer.render(full, expected.done());
    ASSERT_TRUE(expected.succeeded());

    std::atomic<int> calls = 3;
    std::atomic<int> contexts = 0;
    render::Scheduler failing(source, [&] { ++contexts; return std::make_unique<FailingGpu>(calls); }, 0);
    failing.render(full, repaired.done());
    ASSERT_TRUE(repaired.succeeded());
    EXPECT_EQ(contexts, 2);
    EXPECT_TRUE(repaired.get()->image.pixels == expected.get()->image.pixels);
}

TEST(GpuFailure, TooLargeImageIsAnError)
{
    render::NapalmGpu gpu(NO_CACHE);
    const int32_t too_wide = gpu.maxImageSize().width + 1;
    const model::PhotoInfo info = testInfo(too_wide, 1);
    const std::vector<std::byte> samples(size_t(too_wide) * 2);
    EXPECT_THROW(gpu.load(info, samples, false), napalm::Error);
    const auto source = testSource();
    EXPECT_NO_THROW(load(gpu, *source, PHOTO));
}

TEST(GpuRendererThreads, TwoCallersAtOnce)
{
    render::GpuRenderer renderer(testSource());
    const auto image = [&](const model::PhotoId & photo, int32_t width) {
        ImageAnswer answer;
        renderer.render(fullRequest(photo, {width, 200}, Priority::VisibleThumbnail, OutputFormat::Rgba8), answer.done());
        return answer.get().value().image.pixels;
    };
    const auto first = image(PHOTO, 300), second = image(OTHER, 310);
    std::atomic<int> wrong = 0;
    {
        std::jthread one([&] { for (int i = 0; i < 100; ++i) wrong += image(PHOTO, 300) != first; });
        std::jthread two([&] { for (int i = 0; i < 100; ++i) wrong += image(OTHER, 310) != second; });
    }
    EXPECT_EQ(wrong, 0);
}

TEST(GpuRendererMemory, DoesNotGrowWhenCreatedAgain)
{
#ifdef _WIN32
    const auto source = testSource();
    const auto once = [&] {
        render::GpuRenderer renderer(source);
        ImageAnswer answer;
        renderer.render(fullRequest(PHOTO, {1200, 800}, Priority::VisiblePreview, OutputFormat::Rgba8), answer.done());
        ASSERT_TRUE(answer.succeeded());
    };
    // the driver keeps some memory at first, but a leak grows in every round
    double growth = std::numeric_limits<double>::max();
    for (int round = 0; round < 4; ++round)
    {
        const double before = double(privateMemory());
        for (int i = 0; i < 10; ++i)
            once();
        growth = std::min(growth, double(privateMemory()) - before);
    }
    EXPECT_LT(growth, 10.0 * (1 << 20)) << "one image and one photo need more than 1 MB each time";
#else
    GTEST_SKIP() << "memory is only measured on Windows";
#endif
}

TEST(GpuKernelCache, IsInTheGivenFolder)
{
    const auto folder = std::filesystem::temp_directory_path() / "phausis_render_kernels";
    std::filesystem::remove_all(folder);
    const auto renderOnce = [&](std::optional<std::filesystem::path> cache) {
        render::GpuRenderer renderer(testSource(), {.kernel_cache = std::move(cache)});
        ImageAnswer answer;
        renderer.render(request(PHOTO), answer.done());
        ASSERT_TRUE(answer.succeeded());
    };
    renderOnce(std::filesystem::path());
    EXPECT_FALSE(std::filesystem::exists(folder));
    renderOnce(folder);
    ASSERT_TRUE(std::filesystem::exists(folder));
    EXPECT_FALSE(std::filesystem::is_empty(folder));
    for (const auto & entry : std::filesystem::directory_iterator(folder))
        std::ofstream(entry.path(), std::ios::binary | std::ios::trunc) << "damaged";
    renderOnce(folder);
    std::filesystem::remove_all(folder);
}
