#include "dev/preview_renderer.h"

#include <algorithm>
#include <cmath>
#include <execution>
#include <numeric>
#include <utility>
#include <model/geometry.h>

namespace desktop::dev
{
namespace
{
constexpr float GAMMA = 2.2f;
constexpr float NEUTRAL_TEMPERATURE = 5500.0f;

model::Image halved(const model::Image & image)
{
    model::Image half{{image.size.width / 2, image.size.height / 2}, image.format, {}};
    half.pixels.resize(size_t(half.size.width) * half.size.height * 3);
    const size_t row = size_t(image.size.width) * 3;
    for (int y = 0; y < half.size.height; ++y)
        for (int x = 0; x < half.size.width * 3; ++x)
        {
            const size_t from = size_t(y) * 2 * row + size_t(x / 3) * 6 + x % 3;
            const int sum = int(image.pixels[from]) + int(image.pixels[from + 3]) + int(image.pixels[from + row]) +
                int(image.pixels[from + row + 3]);
            half.pixels[size_t(y) * half.size.width * 3 + x] = std::byte(sum / 4);
        }
    return half;
}

std::array<uint8_t, 256> table(float gain)
{
    std::array<uint8_t, 256> result;
    for (int i = 0; i < 256; ++i)
        result[i] = uint8_t(std::lround(255.0f *
            std::min(1.0f, std::pow(std::pow(float(i) / 255.0f, GAMMA) * gain, 1.0f / GAMMA))));
    return result;
}

std::array<std::array<uint8_t, 256>, 3> looks(const model::RenderRequest & request)
{
    const float exposure = std::exp2(request.state->tone.exposure);
    float red = exposure;
    float green = exposure;
    float blue = exposure;
    if (request.state->white_balance.custom)
    {
        const float warm = std::sqrt(request.white_balance.temperature() / NEUTRAL_TEMPERATURE);
        red *= warm;
        blue /= warm;
        green *= std::exp2(-request.white_balance.tint() / 200.0f);
    }
    return {table(red), table(green), table(blue)};
}
}

PreviewRenderer::PreviewRenderer(std::shared_ptr<model::PhotoSource> source, std::chrono::milliseconds delay) :
    m_source(std::move(source)), m_delay(delay), m_thread([this] { loop(); })
{
}

PreviewRenderer::~PreviewRenderer()
{
    {
        const std::lock_guard lock(m_mutex);
        m_stop = true;
    }
    m_changed.notify_all();
    m_thread.join();
    for (const Job & job : m_jobs)
        job.done(std::unexpected(model::Error{model::ErrorCode::Cancelled, "the renderer has ended"}));
}

void PreviewRenderer::render(model::RenderRequest request, RenderDone done)
{
    RenderDone replaced;
    {
        const std::lock_guard lock(m_mutex);
        const auto waiting = std::ranges::find_if(m_jobs, [&](const Job & job) {
            return request.view && job.request.view == request.view;
        });
        if (waiting != m_jobs.end())
        {
            replaced = std::move(waiting->done);
            m_jobs.erase(waiting);
        }
        m_jobs.push_back({std::move(request), std::move(done)});
    }
    m_changed.notify_all();
    if (replaced)
        replaced(std::unexpected(model::Error{model::ErrorCode::Replaced, "a newer request took its place"}));
}

void PreviewRenderer::probe(const model::PhotoId &, model::Point, float, ProbeDone done)
{
    done(std::unexpected(model::Error{model::ErrorCode::Unsupported, "not part of the test renderer"}));
}

void PreviewRenderer::setDelay(std::chrono::milliseconds delay)
{
    m_delay = delay;
}

int PreviewRenderer::finished() const
{
    return m_finished;
}

void PreviewRenderer::loop()
{
    std::unique_lock lock(m_mutex);
    while (true)
    {
        m_changed.wait(lock, [this] { return m_stop || !m_jobs.empty(); });
        if (m_stop)
            return;
        Job job = std::move(m_jobs.front());
        m_jobs.pop_front();
        lock.unlock();
        runJob(job);
        lock.lock();
    }
}

void PreviewRenderer::runJob(Job & job)
{
    model::Result<model::RenderResult> result = calculate(job.request);
    std::this_thread::sleep_for(m_delay.load());
    ++m_finished;
    job.done(std::move(result));
}

model::Result<const PreviewRenderer::Photo *> PreviewRenderer::load(const model::PhotoId & id)
{
    if (m_photo && m_photo->id == id)
        return &*m_photo;
    const model::Result<model::PhotoInfo> info = m_source->readInfo(id);
    if (!info)
        return std::unexpected(info.error());
    model::Result<model::Image> preview = m_source->readPreview(id, info->sensor.size.width);
    if (!preview)
        return std::unexpected(preview.error());
    if (preview->format != model::OutputFormat::Rgb8)
        return std::unexpected(model::Error{model::ErrorCode::Unsupported, "unexpected format of the preview"});
    m_photo = Photo{id, *info, {}};
    m_photo->levels.push_back(std::move(*preview));
    while (m_photo->levels.back().size.width > 400)
        m_photo->levels.push_back(halved(m_photo->levels.back()));
    return &*m_photo;
}

model::Result<model::RenderResult> PreviewRenderer::calculate(const model::RenderRequest & request)
{
    if (request.format == model::OutputFormat::Rgb16)
        return std::unexpected(model::Error{model::ErrorCode::Unsupported, "the test renderer writes only 8 bits"});
    const model::Result<const Photo *> loaded = load(request.photo);
    if (!loaded)
        return std::unexpected(loaded.error());
    const Photo & photo = **loaded;

    const color::Geometry geometry = model::geometryOf(photo.info, *request.state);
    const auto position = [&](float x, float y) {
        return geometry.imageToSensor({request.region.x + x * request.region.width,
                                             request.region.y + y * request.region.height});
    };
    const Eigen::Vector2f origin = position(0.0f, 0.0f);
    const Eigen::Vector2f along_x = (position(1.0f, 0.0f) - origin) / float(request.output_size.width);
    const Eigen::Vector2f along_y = (position(0.0f, 1.0f) - origin) / float(request.output_size.height);
    const model::Image * level = &photo.levels.front();
    for (const model::Image & candidate : photo.levels)
        if ((along_x.cwiseAbs().x() + along_y.cwiseAbs().x()) * float(candidate.size.width) >= 1.0f)
            level = &candidate;

    model::RenderResult result;
    result.image = {request.output_size, model::OutputFormat::Rgba8, {}};
    result.image.pixels.resize(size_t(request.output_size.width) * request.output_size.height * 4);
    const auto tables = looks(request);
    std::vector<int> rows(size_t(request.output_size.height));
    std::iota(rows.begin(), rows.end(), 0);
    const model::Size size = level->size;
    std::for_each(std::execution::par, rows.begin(), rows.end(), [&](int row) {
        std::byte * out = result.image.pixels.data() + size_t(row) * request.output_size.width * 4;
        for (int column = 0; column < request.output_size.width; ++column, out += 4)
        {
            const Eigen::Vector2f p = origin + along_x * (float(column) + 0.5f) + along_y * (float(row) + 0.5f);
            const float x = std::clamp(p.x() * float(size.width) - 0.5f, 0.0f, float(size.width - 1));
            const float y = std::clamp(p.y() * float(size.height) - 0.5f, 0.0f, float(size.height - 1));
            const int left = std::min(int(x), size.width - 2);
            const int top = std::min(int(y), size.height - 2);
            const float right_share = x - float(left);
            const float bottom_share = y - float(top);
            const std::byte * in = level->pixels.data() + (size_t(top) * size.width + left) * 3;
            const std::byte * below = in + size_t(size.width) * 3;
            for (int c = 0; c < 3; ++c)
            {
                const float upper = std::lerp(float(in[c]), float(in[c + 3]), right_share);
                const float lower = std::lerp(float(below[c]), float(below[c + 3]), right_share);
                out[c] = std::byte(tables[c][size_t(std::lerp(upper, lower, bottom_share) + 0.5f)]);
            }
            out[3] = std::byte(255);
        }
    });
    if (request.format == model::OutputFormat::Rgb8)
    {
        std::vector<std::byte> & pixels = result.image.pixels;
        for (size_t i = 0; i < pixels.size() / 4; ++i)
            std::copy_n(pixels.begin() + std::ptrdiff_t(i * 4), 3, pixels.begin() + std::ptrdiff_t(i * 3));
        pixels.resize(pixels.size() / 4 * 3);
        result.image.format = request.format;
    }
    return result;
}
}
