#pragma once

#include <atomic>
#include <functional>
#include <optional>
#include <stdexcept>
#include "gpu.h"
#include "request_support.h"

/// What all fake contexts of one test share.
struct FakeGpuState
{
    /// Runs on the render thread at the start of each step, such as "load A" or "render A 0". It can wait or throw.
    std::function<void(const std::string &)> on_step = [](const std::string &) {};
    std::function<void()> on_create = [] {};
    bool has_detail_work = false;
    bool has_memory_for_detail = true;
    bool has_memory_for_two = true;
    std::atomic<uint64_t> bytes_for_detail = 0;
    model::Size max_image_size{20000, 20000};
    std::atomic<int> created = 0;
    std::atomic<int> photos = 0;
    std::atomic<int> most_photos = 0;

    std::vector<std::string> steps() const
    {
        const std::lock_guard lock(mutex);
        return m_steps;
    }
    void add(const std::string & step)
    {
        {
            const std::lock_guard lock(mutex);
            m_steps.push_back(step);
        }
        on_step(step);
    }

    mutable std::mutex mutex;
    std::vector<std::string> m_steps;
};

/// Photos are named by their first sample. Every byte of a rendered row is the number of the row.
class FakeGpu : public render::Gpu
{
public:
    struct Photo : render::GpuPhoto
    {
        Photo(FakeGpuState & state, char name, model::Size size) : state(state), name(name), size(size)
        {
            state.most_photos = std::max(state.most_photos.load(), ++state.photos);
        }
        ~Photo() override { --state.photos; }

        FakeGpuState & state;
        char name;
        model::Size size;
        render::DetailSettings detail;
        std::optional<render::DetailSettings> other;
        int detail_steps = 0;
    };
    static constexpr int DETAIL_STEPS = 3;

    explicit FakeGpu(FakeGpuState & state) : m_state(state)
    {
        ++state.created;
        state.on_create();
    }

    model::Size maxImageSize() const override { return m_state.max_image_size; }
    bool hasLittleMemory() const override { return false; }

    std::unique_ptr<render::GpuPhoto> load(const model::PhotoInfo & info, std::span<const std::byte> samples,
        bool with_highlights) override
    {
        const char name = char(samples[0]);
        m_state.add(std::string("load ") + name);
        auto photo = std::make_unique<Photo>(m_state, name, info.sensor.size);
        photo->detail.highlights = with_highlights;
        return photo;
    }

    bool hasHighlights(const render::GpuPhoto & photo, bool rebuilt) const override
    {
        return !m_state.has_detail_work || static_cast<const Photo &>(photo).detail.highlights == rebuilt;
    }

    bool hasDetail(const render::GpuPhoto & photo, const render::DetailSettings & settings) const override
    {
        const Photo & known = static_cast<const Photo &>(photo);
        return !m_state.has_detail_work || known.detail == settings || known.other == settings;
    }

    void chooseDetail(render::GpuPhoto & photo, const render::DetailSettings & settings, const render::DetailSettings *) override
    {
        Photo & known = static_cast<Photo &>(photo);
        if (known.other == settings)
            std::swap(known.detail, *known.other);
    }

    bool hasTwoDetails(const render::GpuPhoto & photo) const override
    {
        return static_cast<const Photo &>(photo).other.has_value();
    }

    void dropOtherDetail(render::GpuPhoto & photo) override
    {
        m_state.add("drop");
        static_cast<Photo &>(photo).other.reset();
    }

    bool improveDetail(render::GpuPhoto & changed, const render::DetailSettings & settings, const render::DetailSettings * other) override
    {
        Photo & photo = static_cast<Photo &>(changed);
        m_state.add(std::string("detail ") + photo.name);
        if (!m_state.has_memory_for_detail && !settings.isOff())
            return false;
        if (settings.isOff() || ++photo.detail_steps % DETAIL_STEPS == 0)
        {
            if (!other || !m_state.has_memory_for_two)
                photo.other.reset();
            else if (photo.detail == *other)
                photo.other = photo.detail;
            photo.detail = settings;
        }
        return true;
    }

    bool canSharpen(const render::GpuPhoto &, const render::DetailSettings &) const override { return false; }
    size_t keptBytes(const render::GpuPhoto &) const override { return 0; }
    uint64_t bytesForDetail(const render::GpuPhoto &, const render::DetailSettings & settings, const render::DetailSettings *) const override
    {
        return settings.isOff() ? 0 : m_state.bytes_for_detail.load();
    }
    void dropKeptDetail(render::GpuPhoto & photo) override { static_cast<Photo &>(photo).other.reset(); }
    void dropBuffers() override {}

    void render(const render::GpuPhoto &, const render::RenderSetup & setup, const render::Strip & strip,
        const render::WindowImage &, render::StripStatistics * statistics) override
    {
        m_state.add("window " + std::to_string(strip.first_row));
        if (statistics)
            statistics->histogram[1][7] = uint32_t(strip.rows) * setup.output_size.width;
    }

    void render(const render::GpuPhoto & photo, const render::RenderSetup & setup, const render::Strip & strip,
        std::span<std::byte> pixels, render::StripStatistics * statistics) override
    {
        m_state.add(std::string("render ") + static_cast<const Photo &>(photo).name + " " + std::to_string(strip.first_row));
        const size_t row_bytes = setup.output_size.width * render::pixelSize(setup.format);
        if (pixels.size() != row_bytes * strip.rows)
            throw std::logic_error("wrong strip size");
        for (size_t i = 0; i < pixels.size(); ++i)
            pixels[i] = std::byte(strip.first_row + i / row_bytes);
        if (statistics)
        {
            statistics->histogram[1][7] = uint32_t(strip.rows) * setup.output_size.width;
            statistics->clipped = uint32_t(strip.rows) * setup.output_size.width / 4;
        }
    }

    std::vector<Eigen::Vector3f> read(const render::GpuPhoto & photo, const render::PixelRect & area) override
    {
        const model::Size size = static_cast<const Photo &>(photo).size;
        if (area.x < 0 || area.y < 0 || area.width < 1 || area.height < 1 || area.x + area.width > size.width ||
            area.y + area.height > size.height)
            throw std::logic_error("outside of the photo");
        m_state.add("read");
        std::vector<Eigen::Vector3f> pixels;
        for (int32_t y = area.y; y < area.y + area.height; ++y)
            for (int32_t x = area.x; x < area.x + area.width; ++x)
                pixels.push_back({float(x), float(y), 1.0f});
        return pixels;
    }

    std::vector<float> readSensor(const render::GpuPhoto &, const render::PixelRect & area) override
    {
        m_state.add("samples");
        return std::vector<float>(size_t(area.width) * area.height, 0.5f);
    }
private:
    FakeGpuState & m_state;
};
