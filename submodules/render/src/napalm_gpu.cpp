#include "napalm_gpu.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <utility>
#include <CVLight/cv_light.h>
#include <color/levels.h>
#include <color/mosaic.h>
#include <mosaic_noise.h>
#include "noise_model.h"
#include <fringe_measurement.h>
#include <photo_noise.h>

namespace render
{
namespace
{
/// The demosaic step needs both.
const napalm::DeviceRequirements REQUIREMENTS{16200, 256};

const int32_t LARGE_TILE = 1024;
const int32_t SMALLEST_TILE = 256;
const int32_t ROWS_IN_UPLOAD = 256;
const uint64_t MUCH_MEMORY = uint64_t(4) << 30;
const size_t MOST_FREE_BUFFERS = 16;
const size_t LARGEST_FREE_BUFFER = size_t(1) << 20;
const uint64_t MEMORY_FOR_TILES = uint64_t(300) << 20; /// about, for the large ones
const size_t MAX_KNOWN_NOISE = 64;
const float STORED_BLACK = 4096.0f / 65535.0f; /// in photos with a mosaic, so that noise below black is kept
const float ABOVE_ALL_COLOURS = 1024.0f;
const float LOWER_CLIP_LEVEL = 0.995f; /// of the white level, for the log

bool isOutOfMemory(const napalm::Error & error)
{
    return error.code() == VK_ERROR_OUT_OF_DEVICE_MEMORY || error.code() == VK_ERROR_OUT_OF_HOST_MEMORY;
}
}

struct RepairedGroup
{
    struct Saved
    {
        cvl::Retouch::Box box;
        std::unique_ptr<napalm::Buffer> pixels;
    };

    SpotGroup spots;
    std::vector<Saved> saved; /// what was there before each spot
};

/// The photo with one setting of the detail work.
struct DetailResult
{
    std::unique_ptr<napalm::Img> image;
    mutable std::vector<std::unique_ptr<napalm::Img>> halves; /// each half as wide and high as the one before
    mutable size_t finished_halves = 0;
    mutable std::unique_ptr<napalm::Img> measured_light; /// of the image, null until highlights or shadows need it
    mutable std::unique_ptr<napalm::Img> light_base; /// the same for one exposure
    mutable float light_base_exposure = 0.0f;
    mutable std::array<float, 4> halves_white{}; /// the colours in the halves are clipped to it, see clipToWhite()
    mutable std::vector<RepairedGroup> repaired; /// in the image, the halves and the light base
    DetailSettings detail; /// of the image
};

/// It is the result that is shown.
struct NapalmPhoto : GpuPhoto, DetailResult
{
    std::optional<DetailResult> other; /// of the other side of a comparison
    bool too_large_for_two = false;

    /// Only after the first change of the sharpening, because it needs much memory.
    struct ReducedNoise
    {
        DetailSettings settings; /// with any sharpening
        cvl::Detail::Kept kept;
    };
    std::optional<ReducedNoise> reduced_noise;
    bool too_large_to_keep = false;

    model::PhotoInfo info;
    std::unique_ptr<napalm::Img> linear; /// null for a photo without raw data, or when the memory is too small for finished colours
    std::optional<cvl::DetailNoise> measured_noise; /// of finished colours
    color::EvenLevels levels; /// the highest value is 1 in the linear image
    std::optional<cvl::Highlights::Areas> bright_areas; /// empty until highlights are rebuilt

    struct Work
    {
        uint64_t id = 0;
        DetailSettings settings;
        std::unique_ptr<napalm::Img> image; /// null when the reduced noise is kept
        std::optional<cvl::Detail::Kept> kept = {};
        int32_t next_tile = 0;

        bool suits(const DetailSettings & wanted) const
        {
            return kept ? settings.differsOnlyInSharpening(wanted) : settings == wanted;
        }
    };
    std::optional<Work> work;

    float stored_black = 0.0f; /// what the image and its halves hold for black, white is 1
    bool hasFinishedColours() const { return info.sensor.mosaic.pattern == color::MosaicInfo::PATTERN_LINEAR; }
    /// Finished colours have no highlights to rebuild. Fringes that stay are corrected in render().
    DetailSettings possible(DetailSettings settings) const
    {
        settings.highlights &= !hasFinishedColours();
        settings.fringes &= info.lens.fringes && color::isBayer(info.sensor.mosaic);
        return settings;
    }
    uint64_t linearBytes() const { return !linear ? 0 : uint64_t(linear->img_size.x) * linear->img_size.y * (hasFinishedColours() ? 8 : 2); }
    /// In the linear image.
    float black() const { return levels.black / levels.highest; }
    float white() const { return levels.white / levels.highest; }
    /// The colours in the image are multiplied by them.
    std::array<float, 3> scales() const { return detail.highlights ? clipped().scales() : std::array{1.0f, 1.0f, 1.0f}; }
    cvl::Highlights::Photo clipped() const;
};

cvl::Highlights::Photo NapalmPhoto::clipped() const
{
    const model::SensorNoise noise = sensorNoise(info);
    return {linear.get(), info.sensor.mosaic, black(), (levels.highest - levels.black) / (levels.white - levels.black),
        demosaicMultipliers(info), bright_areas ? &*bright_areas : nullptr, noise.scale, noise.offset, demosaicCurve(noise)};
}

namespace
{
/// 2: it has these settings, 1: at least its highlights are right.
int suits(const DetailResult & result, const DetailSettings & settings)
{
    return result.detail == settings ? 2 : result.detail.highlights == settings.highlights ? 1 : 0;
}

const napalm::Img & imageOf(const GpuPhoto & photo)
{
    return *static_cast<const NapalmPhoto &>(photo).image;
}

napalm::ContextOptions withRequirements(napalm::ContextOptions options)
{
    options.requirements = REQUIREMENTS;
    return options;
}

/// The scale without its 1, so that small shifts are exact in 32 bits.
void appendChange(std::vector<float> & numbers, const color::RadialScale & scale)
{
    for (size_t i = 0; i < scale.coefficients.size(); ++i)
        numbers.push_back(float(scale.coefficients[i] - (i == 0 ? 1.0 : 0.0)));
}

/// For detail_edges() in detail.cl.
std::vector<float> fringeNumbers(const color::Fringes & fringes, const napalm::ImgRegion & sensor)
{
    std::vector<float> numbers{float(fringes.centre.x() * sensor.x), float(fringes.centre.y() * sensor.y), float(1.0 / fringes.unit)};
    for (const auto & [radial, offset] : {std::pair(&fringes.red, &fringes.red_offset), std::pair(&fringes.blue, &fringes.blue_offset)})
    {
        appendChange(numbers, *radial);
        numbers.push_back(float(offset->x()));
        numbers.push_back(float(offset->y()));
    }
    return numbers;
}

/// For gridPlace() in colour_steps.h.
void appendGrid(std::vector<float> & numbers, const color::PointGrid & grid, const napalm::ImgRegion & sensor, float scale)
{
    const Eigen::Vector2d size = Eigen::Vector2d(sensor.x, sensor.y) * double(scale);
    const Eigen::Vector2d first = grid.first.cwiseProduct(size), step = grid.step.cwiseProduct(size);
    for (const double value : {double(grid.columns), double(grid.rows), first.x(), first.y(), 1.0 / step.x(), 1.0 / step.y()})
        numbers.push_back(float(value));
}

/// From output pixels to pixels of the halved photo, in the order that readPhoto() in hsv_map_correct.cl expects. The limit is the one of
/// whiteSetup().
std::vector<float> outputToSource(const RenderSetup & setup, const napalm::ImgRegion & sensor, float limit, bool has_fringes)
{
    std::vector<float> numbers(setup.output_to_sensor.begin(), setup.output_to_sensor.end());
    const float scale = std::ldexp(1.0f, -setup.halvings);
    for (size_t i = 0; i < 6; ++i)
        numbers[i] *= scale;
    const bool is_moved = setup.distortion || (setup.fringes && has_fringes);
    numbers.push_back(is_moved ? 1.0f : 0.0f);
    numbers.push_back(setup.vignetting ? 1.0f : 0.0f);
    const size_t gain_map = numbers.size(), gain_table = gain_map + 1;
    numbers.resize(gain_table + 1, 0.0f);
    if (!is_moved && !setup.vignetting && !setup.gains && !setup.gain_table)
        return numbers;
    const auto append_centre = [&](const Eigen::Vector2d & centre, double unit) {
        numbers.push_back(float(centre.x() * sensor.x) * scale);
        numbers.push_back(float(centre.y() * sensor.y) * scale);
        numbers.push_back(float(1.0 / unit) / scale);
    };
    const auto append_colour = [&](const color::RadialScale & radial, const Eigen::Vector2d & offset) {
        appendChange(numbers, radial);
        numbers.push_back(float(offset.x()) * scale);
        numbers.push_back(float(offset.y()) * scale);
    };
    const color::Distortion distortion = setup.distortion.value_or(color::Distortion{});
    append_centre(distortion.centre, distortion.unit);
    appendChange(numbers, distortion.scale);
    const color::Fringes fringes = has_fringes ? setup.fringes.value_or(color::Fringes{}) : color::Fringes{};
    append_centre(fringes.centre, fringes.unit);
    append_colour(fringes.red, fringes.red_offset);
    append_colour(fringes.blue, fringes.blue_offset);
    const color::Vignetting vignetting = setup.vignetting.value_or(color::Vignetting{});
    append_centre(vignetting.centre, vignetting.unit);
    appendChange(numbers, vignetting.light);
    if (setup.gains)
    {
        numbers[gain_map] = float(numbers.size());
        appendGrid(numbers, setup.gains->grid, sensor, scale);
        for (const std::array<float, 3> & gain : setup.gains->gains)
            numbers.insert(numbers.end(), gain.begin(), gain.end());
    }
    if (const color::GainTable * table = setup.gain_table.get())
    {
        numbers[gain_table] = float(numbers.size());
        appendGrid(numbers, table->grid, sensor, scale);
        numbers.push_back(float(table->levels));
        for (const float weight : table->weights)
            numbers.push_back(weight * limit);
        numbers.push_back(table->gamma);
        numbers.insert(numbers.end(), table->gains.begin(), table->gains.end());
    }
    return numbers;
}

cvl::ConvertTo conversion(model::OutputFormat format)
{
    switch (format)
    {
    case model::OutputFormat::Rgb8: return cvl::CONVERT_IMG_TO_BUFFER_RGB8;
    case model::OutputFormat::Rgba8: return cvl::CONVERT_IMG_TO_BUFFER_RGBA8;
    case model::OutputFormat::Rgb16: return cvl::CONVERT_IMG_TO_BUFFER_RGB16;
    }
    throw napalm::Error("unknown output format");
}

std::vector<Eigen::Vector3f> toColours(const napalm::Img & image, const PixelRect & area, float black)
{
    const size_t count = size_t(area.width) * area.height;
    std::vector<uint16_t> values(count * 4);
    image.read(values.data(), napalm::ImgRegion(area.x, area.y, 0), napalm::ImgRegion(area.width, area.height));
    std::vector<Eigen::Vector3f> colours(count);
    for (size_t i = 0; i < count; ++i)
        colours[i] = (Eigen::Array3f(values[i * 4], values[i * 4 + 1], values[i * 4 + 2]) / 65535.0f - black) / (1.0f - black);
    return colours;
}
}

NapalmGpu::NapalmGpu(napalm::ContextOptions options, StageListener listener, std::optional<uint64_t> memory,
    std::function<void(const std::string &)> log) :
    m_context(napalm::createContext("Vulkan", withRequirements(std::move(options)))),
    m_memory(memory.value_or(m_context->getDevice().global_memory)),
    m_listener(std::move(listener)),
    m_log(std::move(log)),
    m_demosaic(*m_context),
    m_highlights(*m_context),
    m_detail(*m_context),
    m_light_base(*m_context),
    m_retouch(*m_context),
    m_colour(*m_context),
    m_tone(*m_context),
    m_picture(*m_context),
    m_convert(*m_context),
    m_histogram(*m_context),
    m_clipped(m_context->createBuffer(sizeof(uint32_t)))
{
}

NapalmGpu::~NapalmGpu() = default;

model::Size NapalmGpu::maxImageSize() const
{
    return {device().max_image_width, device().max_image_height};
}

bool NapalmGpu::hasLittleMemory() const
{
    return device().shares_memory_with_cpu || m_memory < MUCH_MEMORY;
}

const napalm::DeviceInfo & NapalmGpu::device() const
{
    return m_context->getDevice();
}

std::unique_ptr<GpuPhoto> NapalmGpu::load(const model::PhotoInfo & info, std::span<const std::byte> samples,
    bool with_highlights)
{
    const model::SensorInfo & sensor = info.sensor;
    if (sensor.mosaic.pattern == color::MosaicInfo::PATTERN_LINEAR)
        return loadLinear(info, samples);
    color::LinearizationInfo levels = sensor.linearization;
    levels.white_level = color::clipLevel(sensor.mosaic, sensor.linearization, samples, sensor.size.width);
    if (m_log && levels.white_level < LOWER_CLIP_LEVEL * sensor.linearization.white_level)
        m_log(std::format("A photo of the camera {} clips at {}, below its white level {}. It is shown brighter than photos of this camera "
            "without clipped areas.", info.metadata.model, levels.white_level, sensor.linearization.white_level));
    const napalm::DataType type = cvl::toNapalm(sensor.mosaic.data_format);
    const int32_t width = levels.active_area.w, height = levels.active_area.h;

    BufferPtr table;
    if (!levels.linearization_table.empty())
    {
        table.reset(m_context->createBuffer(levels.linearization_table.size() * sizeof(uint16_t), napalm::MEM_FLAG_READ_ONLY));
        table->write(levels.linearization_table.data());
    }
    ImgPtr linear = createImage(napalm::IMG_CHANNEL_FORMAT_R, napalm::DATA_TYPE_UNORM_INT16, width, height);
    napalm::vulkan::BorrowedMemory borrowed;
    if (type == napalm::DATA_TYPE_UNORM_INT16)
        borrowed = napalm::vulkan::borrowMemory(*m_context, const_cast<std::byte *>(samples.data()), samples.size());
    ImgPtr mosaic;
    if (borrowed.buffer)
        m_demosaic.linearize(*borrowed.buffer, borrowed.first_byte, sensor.size.width, *linear, levels, table.get(), true);
    else
    {
        mosaic = createImage(napalm::IMG_CHANNEL_FORMAT_R, type, sensor.size.width, sensor.size.height);
        mosaic->write(samples.data());
        m_demosaic.linearize(mosaic.get(), linear.get(), levels, table.get(), true);
    }
    m_context->finish(0);
    mosaic.reset();
    borrowed = {};
    show(Stage::Linear, *linear);

    auto photo = std::make_unique<NapalmPhoto>();
    photo->image = createImage(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_UNORM_INT16, width, height);
    photo->info = info;
    photo->linear = std::move(linear);
    photo->stored_black = STORED_BLACK;
    photo->levels = color::evenLevels(sensor.linearization, levels.white_level);
    photo->info.noise = noiseUpTo(photo->levels, info);
    if (!isNoiseKnown(info))
        photo->info.noise = measuredNoise(color::SampleReader(sensor.mosaic, sensor.linearization, samples, sensor.size.width), sensor.mosaic,
            sensor.linearization.active_area, isoOf(info), *photo->info.noise);
    demosaic(*photo, with_highlights);
    show(Stage::Demosaiced, *photo->image);
    return photo;
}

std::unique_ptr<GpuPhoto> NapalmGpu::loadLinear(const model::PhotoInfo & info, std::span<const std::byte> samples)
{
    const color::LinearizationInfo & levels = info.sensor.linearization;
    const color::Rect2i & area = levels.active_area;
    std::vector<uint16_t> shares(65536);
    for (size_t i = 0; i < shares.size(); ++i)
        shares[i] = uint16_t(std::lround(std::clamp((float(i) - levels.black_level) / (levels.white_level - levels.black_level), 0.0f, 1.0f) * 65535.0f));

    auto photo = std::make_unique<NapalmPhoto>();
    photo->info = info;
    photo->levels = {0.0f, 1.0f, 1.0f};
    photo->image = createImage(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_UNORM_INT16, area.w, area.h);
    const uint16_t * values = reinterpret_cast<const uint16_t *>(samples.data());
    std::vector<uint16_t> strip(size_t(area.w) * std::min(area.h, ROWS_IN_UPLOAD) * 4);
    for (int32_t first = 0; first < area.h; first += ROWS_IN_UPLOAD)
    {
        const int32_t rows = std::min(area.h - first, ROWS_IN_UPLOAD);
        uint16_t * pixel = strip.data();
        for (int32_t y = 0; y < rows; ++y)
        {
            const uint16_t * colour = values + (size_t(area.y + first + y) * info.sensor.size.width + area.x) * 3;
            for (int32_t x = 0; x < area.w; ++x, pixel += 4, colour += 3)
            {
                pixel[0] = shares[colour[0]];
                pixel[1] = shares[colour[1]];
                pixel[2] = shares[colour[2]];
                pixel[3] = 65535;
            }
        }
        photo->image->write(strip.data(), napalm::ImgRegion(0, first, 0), napalm::ImgRegion(area.w, rows));
    }
    try
    {
        photo->linear = createImage(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_UNORM_INT16, area.w, area.h);
        m_demosaic.copyColours(*photo->image, *photo->linear, napalm::ImgRegion(0, 0));
        m_context->finish(0);
    }
    catch (const napalm::Error & error)
    {
        if (!isOutOfMemory(error))
            throw;
        photo->linear.reset();
    }
    std::array<float, 3> multipliers = demosaicMultipliers(info);
    for (float & value : multipliers)
        value /= demosaicMultipliers(info)[1];
    photo->measured_noise = measureNoise({{values, samples.size() / sizeof(uint16_t)}, info.sensor.size.width, area}, multipliers, info.noise);
    show(Stage::Demosaiced, *photo->image);
    return photo;
}

void NapalmGpu::prepareImage(NapalmPhoto & photo, const DetailSettings & settings, const DetailSettings * other)
{
    if (other)
        replaceImage(photo, createImage(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_UNORM_INT16, photo.image->img_size.x,
            photo.image->img_size.y), other);
    photo.finished_halves = 0;
    photo.measured_light.reset();
    photo.light_base.reset();
    photo.repaired.clear();
    photo.detail = {.highlights = !settings.highlights}; // it is not ready when the next step fails
}

void NapalmGpu::demosaic(NapalmPhoto & photo, bool with_highlights)
{
    if (photo.hasFinishedColours())
        m_demosaic.copyColours(*photo.linear, *photo.image, napalm::ImgRegion(0, 0));
    else if (with_highlights)
    {
        m_highlights.demosaic(clippedPhoto(photo), *photo.image, m_demosaic, photo.stored_black);
        m_highlights.markBlown(photo.clipped(), *photo.image);
    }
    else
    {
        const model::SensorNoise noise = sensorNoise(photo.info);
        m_demosaic.demosaic(photo.linear.get(), photo.image.get(), photo.info.sensor.mosaic,
            {.black = photo.black(), .white = photo.white(), .brightest = photo.white(), .multipliers = demosaicMultipliers(photo.info),
                .output_black = photo.stored_black, .noise_scale = noise.scale, .noise_offset = noise.offset, .curve = demosaicCurve(noise)});
    }
    m_context->finish(0);
    photo.detail = {.highlights = with_highlights};
}

cvl::Highlights::Photo NapalmGpu::clippedPhoto(NapalmPhoto & photo)
{
    if (!photo.bright_areas)
        photo.bright_areas = m_highlights.findAreas(photo.clipped());
    return photo.clipped();
}

bool NapalmGpu::hasHighlights(const GpuPhoto & photo, bool rebuilt) const
{
    const NapalmPhoto & known = static_cast<const NapalmPhoto &>(photo);
    return !known.linear || known.hasFinishedColours() || known.detail.highlights == rebuilt || (known.other && known.other->detail.highlights == rebuilt);
}

bool NapalmGpu::hasDetail(const GpuPhoto & photo, const DetailSettings & asked) const
{
    const NapalmPhoto & known = static_cast<const NapalmPhoto &>(photo);
    const DetailSettings settings = known.possible(asked);
    return (!known.linear && !known.hasFinishedColours()) || known.detail == settings || (known.other && known.other->detail == settings);
}

void NapalmGpu::chooseDetail(GpuPhoto & changed, const DetailSettings & asked, const DetailSettings * other)
{
    NapalmPhoto & photo = static_cast<NapalmPhoto &>(changed);
    if (!photo.other)
        return;
    const DetailSettings settings = photo.possible(asked);
    const int shown = suits(photo, settings), hidden = suits(*photo.other, settings);
    if (hidden > shown || (hidden == shown && other && photo.detail == photo.possible(*other)))
        std::swap(static_cast<DetailResult &>(photo), *photo.other);
}

bool NapalmGpu::hasTwoDetails(const GpuPhoto & photo) const
{
    return static_cast<const NapalmPhoto &>(photo).other.has_value();
}

void NapalmGpu::dropOtherDetail(GpuPhoto & changed)
{
    NapalmPhoto & photo = static_cast<NapalmPhoto &>(changed);
    photo.other.reset();
    photo.too_large_for_two = false;
}

/// Two results with their halves, the linear image, the image in work and its tiles. Half of the memory is left for the
/// window and other programs.
bool NapalmGpu::hasRoomForTwo(const NapalmPhoto & photo) const
{
    const uint64_t pixels = uint64_t(photo.image->img_size.x) * photo.image->img_size.y;
    const uint64_t result = pixels * 8 + pixels * 8 / 3;
    return !photo.too_large_for_two && 2 * result + photo.linearBytes() + pixels * 8 + MEMORY_FOR_TILES <= m_memory / 2;
}

/// Much less than half, because it only saves time.
bool NapalmGpu::hasRoomToKeep(const NapalmPhoto & photo, bool has_two_details) const
{
    const uint64_t pixels = uint64_t(photo.image->img_size.x) * photo.image->img_size.y;
    const uint64_t result = pixels * 8 + pixels * 8 / 3;
    const uint64_t results = has_two_details ? 2 * result + pixels * 8 : result;
    return !photo.too_large_to_keep &&
        results + photo.linearBytes() + pixels * cvl::Detail::Kept::BYTES + MEMORY_FOR_TILES <= m_memory / 4;
}

bool NapalmGpu::canSharpen(const GpuPhoto & photo, const DetailSettings & settings) const
{
    const NapalmPhoto & known = static_cast<const NapalmPhoto &>(photo);
    return known.reduced_noise && known.reduced_noise->settings.differsOnlyInSharpening(known.possible(settings));
}

size_t NapalmGpu::keptBytes(const GpuPhoto & photo) const
{
    const NapalmPhoto & known = static_cast<const NapalmPhoto &>(photo);
    const bool is_kept = known.reduced_noise || (known.work && known.work->kept);
    return is_kept ? size_t(known.image->img_size.x) * known.image->img_size.y * cvl::Detail::Kept::BYTES : 0;
}

bool NapalmGpu::willKeep(const NapalmPhoto & photo, const DetailSettings & settings, bool has_two_details) const
{
    const auto only_sharpens = [&](const DetailResult & result) {
        return !result.detail.isOff() && result.detail.differsOnlyInSharpening(settings);
    };
    return (only_sharpens(photo) || (photo.other && only_sharpens(*photo.other))) && hasRoomToKeep(photo, has_two_details);
}

uint64_t NapalmGpu::bytesForDetail(const GpuPhoto & photo, const DetailSettings & asked, const DetailSettings * other) const
{
    const NapalmPhoto & known = static_cast<const NapalmPhoto &>(photo);
    const DetailSettings settings = known.possible(asked);
    const bool goes_on = known.work && known.work->id == m_detail_work && known.work->suits(settings);
    if (settings.isOff() || goes_on || canSharpen(photo, settings))
        return 0;
    const uint64_t pixels = uint64_t(known.image->img_size.x) * known.image->img_size.y;
    const bool has_two = other && hasRoomForTwo(known);
    return pixels * (willKeep(known, settings, has_two) ? cvl::Detail::Kept::BYTES : 8) + (has_two ? pixels * 8 + pixels * 8 / 3 : 0) +
        (hasLittleMemory() ? MEMORY_FOR_TILES / 2 : MEMORY_FOR_TILES);
}

void NapalmGpu::dropKeptDetail(GpuPhoto & changed)
{
    NapalmPhoto & photo = static_cast<NapalmPhoto &>(changed);
    if (photo.work && photo.work->kept)
    {
        photo.work.reset();
        m_detail.releaseMemory();
    }
    photo.reduced_noise.reset();
    photo.other.reset();
    photo.too_large_to_keep = true;
    photo.too_large_for_two = true;
}

void NapalmGpu::dropBuffers()
{
    ++m_detail_work;
    m_detail.releaseMemory();
    m_free_buffers.clear();
    m_pixels.reset();
    m_stages = {};
}

void NapalmGpu::replaceImage(NapalmPhoto & photo, ImgPtr image, const DetailSettings * other)
{
    DetailResult old = std::exchange(static_cast<DetailResult &>(photo), DetailResult{.image = std::move(image)});
    if (!other)
        photo.other.reset();
    else if (!photo.other || suits(old, *other) > suits(*photo.other, *other))
    {
        photo.other = std::move(old);
        return;
    }
    photo.halves = std::move(old.halves);
}

bool NapalmGpu::improveDetail(GpuPhoto & changed, const DetailSettings & asked, const DetailSettings * asked_other)
{
    NapalmPhoto & photo = static_cast<NapalmPhoto &>(changed);
    if (!photo.linear)
        return false;
    const DetailSettings settings = photo.possible(asked), other = photo.possible(asked_other ? *asked_other : asked);
    const DetailSettings * kept = asked_other && hasRoomForTwo(photo) ? &other : nullptr;
    if (photo.reduced_noise && !hasRoomToKeep(photo, kept))
        photo.reduced_noise.reset();
    try
    {
        takeDetailStep(photo, settings, kept);
        return true;
    }
    catch (const napalm::Error & error)
    {
        const bool keeps_noise = keptBytes(photo) > 0;
        if (!isOutOfMemory(error) || (settings.isOff() && !kept && !keeps_noise))
            throw;
        photo.work.reset();
        m_detail.releaseMemory();
        if (keeps_noise)
        {
            photo.reduced_noise.reset();
            photo.too_large_to_keep = true;
            return true;
        }
        if (!kept)
            return false;
        photo.other.reset();
        photo.too_large_for_two = true;
        return true;
    }
}

void NapalmGpu::takeDetailStep(NapalmPhoto & photo, const DetailSettings & settings, const DetailSettings * other)
{
    const color::MosaicInfo & mosaic = photo.info.sensor.mosaic;
    if (!other)
        photo.other.reset();
    if (settings.isOff())
    {
        photo.work.reset();
        prepareImage(photo, settings, other);
        demosaic(photo, settings.highlights);
        return;
    }
    if (canSharpen(photo, settings))
    {
        photo.work.reset();
        prepareImage(photo, settings, other);
        m_detail.sharpen(photo.reduced_noise->kept, detailValues(settings, isoOf(photo.info)).sharpening, *photo.image, photo.stored_black);
        m_context->finish(0);
        photo.detail = settings;
        return;
    }
    if (!photo.work || photo.work->id != m_detail_work || !photo.work->suits(settings))
    {
        ImgPtr image = photo.work ? std::move(photo.work->image) : nullptr;
        photo.work.reset();
        photo.reduced_noise.reset();
        const bool keeps = willKeep(photo, settings, other);
        if (keeps)
            image.reset();
        startDetail(photo, settings);
        if (settings.highlights)
            m_detail.repairHighlights(m_highlights, clippedPhoto(photo));
        photo.work = NapalmPhoto::Work{++m_detail_work, settings};
        if (keeps)
        {
            cvl::Detail::Kept & kept = photo.work->kept.emplace();
            kept = m_detail.reserveKept();
        }
        else if (!image)
            image = createImage(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_UNORM_INT16, photo.image->img_size.x, photo.image->img_size.y);
        photo.work->image = std::move(image);
        m_context->finish(0);
        return;
    }
    NapalmPhoto::Work & work = *photo.work;
    if (work.next_tile < m_detail.tileCount())
    {
        const auto process = [&](auto & output) {
            m_detail.processTile(work.next_tile++, *photo.linear, photo.black(), photo.white(), mosaic, m_demosaic, output);
        };
        work.kept ? process(*work.kept) : process(*work.image);
        m_context->finish(0);
        return;
    }
    if (work.kept)
    {
        m_detail.finish(*work.kept);
        if (settings.highlights)
            m_highlights.markBlown(clippedPhoto(photo), *work.kept->colours);
        photo.reduced_noise = {work.settings, std::move(*work.kept)};
        photo.work.reset();
        return;
    }
    m_detail.finish(*work.image, photo.stored_black);
    if (settings.highlights)
        m_highlights.markBlown(clippedPhoto(photo), *work.image);
    m_context->finish(0);
    replaceImage(photo, std::move(work.image), other);
    photo.detail = settings;
    photo.work.reset();
    m_detail.releaseMemory();
}

const cvl::DetailNoise & NapalmGpu::noiseOf(const model::PhotoInfo & info)
{
    const model::SensorNoise sensor = sensorNoise(info);
    const std::array<float, 3> multipliers = demosaicMultipliers(info);
    const bool is_xtrans = info.sensor.mosaic.pattern == color::MosaicInfo::PATTERN_XTRANS;
    const auto known = std::ranges::find_if(m_known_noise, [&](const KnownNoise & k) {
        return k.sensor.scale == sensor.scale && k.sensor.offset == sensor.offset && k.multipliers == multipliers &&
            k.is_xtrans == is_xtrans;
    });
    if (known != m_known_noise.end())
        return known->noise;

    std::array<float, 3> relative = multipliers;
    for (float & value : relative)
        value /= multipliers[1];
    const int32_t side = NoisePatches::SIDE;
    const ImgPtr mosaic = createImage(napalm::IMG_CHANNEL_FORMAT_R, napalm::DATA_TYPE_FLOAT, side, side);
    const ImgPtr colours = createImage(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_FLOAT, side, side);
    mosaic->write(noisePatches(sensor, relative, info.sensor.mosaic).mosaic.data());
    m_demosaic.demosaic(mosaic.get(), colours.get(), info.sensor.mosaic,
        {.multipliers = multipliers, .lowest = -10.0f, .highest = 10.0f, .noise_scale = sensor.scale, .noise_offset = sensor.offset,
            .curve = demosaicCurve(sensor)});
    std::vector<float> values(size_t(side) * side * 4);
    colours->read(values.data());
    if (m_known_noise.size() >= MAX_KNOWN_NOISE)
        m_known_noise.erase(m_known_noise.begin());
    return m_known_noise.emplace_back(sensor, multipliers, is_xtrans, measureNoise(values, sensor, relative)).noise;
}

void NapalmGpu::startDetail(const NapalmPhoto & photo, const DetailSettings & settings)
{
    const model::PhotoInfo & info = photo.info;
    const cvl::DetailNoise & noise = photo.measured_noise ? *photo.measured_noise : noiseOf(info);
    cvl::DetailValues values = detailValues(settings, isoOf(info));
    const color::Rect2i & area = info.sensor.linearization.active_area;
    if (info.lens.fringes)
    {
        const bool is_measured = settings.fringes && info.lens.fringes_source == model::LensDataSource::Measured;
        const color::Fringes fringes = is_measured ? beforeDemosaicing(*info.lens.fringes) : *info.lens.fringes;
        std::ranges::copy(fringeNumbers(fringes, napalm::ImgRegion(area.w, area.h)), values.fringes.begin());
        values.moves_colours = settings.fringes;
    }
    for (int32_t tile = hasLittleMemory() ? LARGE_TILE / 2 : LARGE_TILE;; tile /= 2)
    {
        try
        {
            m_detail.start(napalm::ImgRegion(area.w, area.h), tile, noise, values);
            return;
        }
        catch (const napalm::Error &)
        {
            m_detail.releaseMemory();
            if (tile <= SMALLEST_TILE)
                throw;
        }
    }
}

std::unique_ptr<GpuPhoto> NapalmGpu::loadDemosaiced(model::Size size, std::span<const uint16_t> colours)
{
    if (colours.size() != size_t(size.width) * size.height * 4)
        throw napalm::Error("wrong number of colour values");
    auto photo = std::make_unique<NapalmPhoto>();
    photo->image = createImage(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_UNORM_INT16, size.width, size.height);
    photo->image->write(colours.data());
    return photo;
}

void NapalmGpu::render(const GpuPhoto & photo, const RenderSetup & setup, const Strip & strip,
    std::span<std::byte> pixels, StripStatistics * statistics)
{
    napalm::Img & tone = toneImage(setup.output_size.width, strip.rows);
    calculate(prepare(photo, setup), setup, strip, tone);
    show(Stage::Tone, tone, strip.first_row);
    const napalm::Img * result = &tone;
    if (m_output_space.buffer)
    {
        napalm::Img & converted = *stages(setup.output_size.width, strip.rows).colour;
        m_tone.toOutputSpace(&tone, &converted, m_output_space.buffer.get());
        result = &converted;
    }

    const size_t bytes = size_t(setup.output_size.width) * strip.rows * pixelSize(setup.format);
    if (!m_pixels || m_pixels->buff_size < bytes)
    {
        m_pixels.reset();
        m_pixels.reset(m_context->createBuffer(bytes));
    }
    m_convert.convertToBuffer(*result, *m_pixels, conversion(setup.format), strip.first_row);
    if (statistics)
    {
        startStatistics(*result, {0, strip.rows, strip.first_row});
        readStatistics(*statistics);
    }
    m_pixels->read(pixels.data(), 0, pixels.size());
}

void NapalmGpu::render(const GpuPhoto & photo, const RenderSetup & setup, const Strip & strip,
    const WindowImage & target, StripStatistics * statistics)
{
    const ImgPtr picture = napalm::vulkan::borrowImage(*m_context, target.image(), target.view(),
        napalm::ImgRegion(setup.output_size.width, setup.output_size.height), strip.first_row == 0);
    calculateForWindow(prepare(photo, setup), setup, strip, *picture);
    if (statistics)
        startStatistics(*picture, {strip.first_row, strip.rows, strip.first_row});
    if (strip.first_row + strip.rows == setup.output_size.height)
        napalm::vulkan::makeShowable(*m_context, *picture);
    if (statistics)
        readStatistics(*statistics);
    m_context->finish(0);
}

NapalmGpu::Inputs NapalmGpu::prepare(const GpuPhoto & photo, const RenderSetup & setup)
{
    repairSpots(photo, setup.spots);
    const NapalmPhoto & known = static_cast<const NapalmPhoto &>(photo);
    const std::array<float, 3> scales = known.scales();
    const WhiteSetup white = whiteSetup(setup, scales, known.stored_black);
    upload(m_output_to_source, outputToSource(setup, imageOf(photo).img_size, white.limit, !known.detail.fringes));
    upload(m_camera_to_pro_photo, white.camera_to_pro_photo);
    const std::vector<float> gradients = localNumbers(setup, scales, white.limit);
    std::vector<float> white_numbers(white.camera_white.begin(), white.camera_white.end()), light = lightNumbers(setup, white.headroom);
    white_numbers.append_range(gradients);
    light.append_range(gradients);
    upload(m_camera_white, white_numbers);
    if (setup.local && setup.local->movesWhite())
    {
        std::array<float, 11> uncut = white.camera_white;
        for (size_t i = 0; i < 3; ++i)
            uncut[i] = setup.camera_white[i] * scales[i] * ABOVE_ALL_COLOURS; // without the limit, which changes with the sliders
        uncut[3] = 1.0f;
        upload(m_uncut_white, uncut);
    }
    upload(m_hue_sat_map, setup.hue_sat_map);
    upload(m_look_table, setup.look_table);
    upload(m_look_curve, setup.look_curve);
    upload(m_look_stage, setup.look_stage);
    upload(m_tone_curve, setup.tone_curve);
    upload(m_user_curve, setup.user_curve);
    upload(m_pro_photo_to_output, setup.pro_photo_to_output);
    upload(m_output_space, setup.output_space);
    upload(m_light, light);
    const bool uses_base = setup.local ? setup.local->usesBase() : setup.light && setup.light->usesBase();
    const napalm::Img * light_base = uses_base ? &lightBase(photo, setup.local ? setup.local->light.exposure : setup.light->exposure) : nullptr;
    if (light_base)
        upload(m_base, baseNumbers(setup, imageOf(photo).img_size, white.limit,
            demosaicMultipliers(known.info), scales));
    return {sourceImage(photo, setup), light_base, white};
}

void NapalmGpu::calculate(const Inputs & inputs, const RenderSetup & setup, const Strip & strip, napalm::Img & target)
{
    const WhiteSetup & white = inputs.white;
    Stages & images = stages(setup.output_size.width, strip.rows);
    m_colour(&inputs.photo, images.colour.get(), m_camera_to_pro_photo.buffer.get(), m_camera_white.buffer.get(),
        m_output_to_source.buffer.get(), m_hue_sat_map.image.get(), white.exposure, setup.black, m_look_table.image.get(),
        0, strip.first_row, white.headroom, inputs.light_base, m_base.buffer.get(), setup.local.has_value());
    show(Stage::Colour, *images.colour, strip.first_row);
    const std::optional<int32_t> row_with_gradients = setup.local ? std::optional(strip.first_row) : std::nullopt;
    if (m_look_curve.image)
        m_tone.applyLook(images.colour.get(), &target, m_look_curve.image.get(),
            m_look_stage.buffer.get(), m_user_curve.image.get(), m_pro_photo_to_output.buffer.get(), setup.keeps_hue, 0, m_light.buffer.get(),
            m_output_space.buffer != nullptr, row_with_gradients);
    else
        m_tone(images.colour.get(), &target, m_tone_curve.image.get(),
            m_user_curve.image.get(), m_pro_photo_to_output.buffer.get(), setup.keeps_hue, 0, m_light.buffer.get(), m_output_space.buffer != nullptr,
            row_with_gradients);
}

void NapalmGpu::calculateForWindow(const Inputs & inputs, const RenderSetup & setup, const Strip & strip, napalm::Img & target)
{
    m_picture({.photo = inputs.photo,
                  .camera_to_pro_photo = *m_camera_to_pro_photo.buffer,
                  .camera_white = *m_camera_white.buffer,
                  .output_to_photo = *m_output_to_source.buffer,
                  .pro_photo_to_output = *m_pro_photo_to_output.buffer,
                  .curve = m_look_curve.image ? *m_look_curve.image : *m_tone_curve.image,
                  .light_base = inputs.light_base,
                  .base = inputs.light_base ? m_base.buffer.get() : nullptr,
                  .hue_sat_map = m_hue_sat_map.image.get(),
                  .look_table = m_look_table.image.get(),
                  .look_stage = m_look_curve.image ? m_look_stage.buffer.get() : nullptr,
                  .user_curve = m_user_curve.image.get(),
                  .light = m_light.buffer.get(),
                  .first_row = strip.first_row,
                  .size = napalm::ImgRegion(setup.output_size.width, strip.rows),
                  .headroom = inputs.white.headroom,
                  .exposure = inputs.white.exposure,
                  .black = setup.black,
                  .keeps_hue = setup.keeps_hue,
                  .has_gradients = setup.local.has_value()},
        target);
}

void NapalmGpu::startStatistics(const napalm::Img & image, const cvl::HistogramRows & rows)
{
    const uint32_t none = 0;
    m_clipped->write(&none);
    m_histogram(&image, 0, rows);
    m_histogram.countClipped(&image, m_clipped.get(), 0, rows);
}

void NapalmGpu::readStatistics(StripStatistics & statistics)
{
    m_histogram.getHistogram()->read(statistics.histogram.data(), 0, sizeof(statistics.histogram));
    m_clipped->read(&statistics.clipped);
}

std::vector<Eigen::Vector3f> NapalmGpu::read(const GpuPhoto & photo, const PixelRect & area)
{
    repairSpots(photo, {});
    const NapalmPhoto & known = static_cast<const NapalmPhoto &>(photo);
    std::vector<Eigen::Vector3f> colours = toColours(*known.image, area, known.stored_black);
    const std::array<float, 3> scales = known.scales();
    for (Eigen::Vector3f & colour : colours)
        colour.array() /= Eigen::Map<const Eigen::Array3f>(scales.data());
    return colours;
}

std::vector<float> NapalmGpu::readSensor(const GpuPhoto & photo, const PixelRect & area)
{
    const NapalmPhoto & known = static_cast<const NapalmPhoto &>(photo);
    if (!known.linear || known.hasFinishedColours())
    {
        const std::vector<Eigen::Vector3f> colours = read(photo, area);
        const color::MosaicInfo mosaic{.pattern = color::MosaicInfo::PATTERN_RGGB};
        std::vector<float> values(colours.size());
        for (size_t i = 0; i < values.size(); ++i)
            values[i] = colours[i][color::colourAt(mosaic, area.x + int32_t(i) % area.width, area.y + int32_t(i) / area.width)];
        return values;
    }
    std::vector<uint16_t> samples(size_t(area.width) * area.height);
    known.linear->read(samples.data(), napalm::ImgRegion(area.x, area.y, 0), napalm::ImgRegion(area.width, area.height));
    const float black = known.black(), scale = 1.0f / (known.white() - black);
    std::vector<float> values(samples.size());
    std::ranges::transform(samples, values.begin(), [&](uint16_t sample) { return (float(sample) / 65535.0f - black) * scale; });
    return values;
}

NapalmGpu::BufferPtr NapalmGpu::bufferFor(size_t size)
{
    const auto fitting = std::ranges::find_if(m_free_buffers, [&](const BufferPtr & buffer) { return buffer->buff_size >= size; });
    if (fitting == m_free_buffers.end())
        return BufferPtr(m_context->createBuffer(size));
    BufferPtr buffer = std::move(*fitting);
    m_free_buffers.erase(fitting);
    return buffer;
}

void NapalmGpu::repairSpots(const GpuPhoto & photo, const model::Spots & spots)
{
    const NapalmPhoto & original = static_cast<const NapalmPhoto &>(photo);
    if (spots.empty() && original.repaired.empty())
        return;
    napalm::Img & image = *original.image;
    std::vector<SpotGroup> wanted = planSpots(spots, {image.img_size.x, image.img_size.y});
    std::vector<cvl::Retouch::Box> changed;
    std::erase_if(original.repaired, [&](RepairedGroup & group) {
        if (std::erase(wanted, group.spots) > 0)
            return false;
        while (!group.saved.empty())
        {
            RepairedGroup::Saved & last = group.saved.back();
            m_retouch.restore(image, last.box, *last.pixels);
            changed.push_back(last.box);
            if (m_free_buffers.size() < MOST_FREE_BUFFERS && last.pixels->buff_size <= LARGEST_FREE_BUFFER)
                m_free_buffers.push_back(std::move(last.pixels));
            group.saved.pop_back();
        }
        return true;
    });
    for (SpotGroup & spots_of_group : wanted)
    {
        RepairedGroup group{std::move(spots_of_group)};
        for (const cvl::Retouch::Spot & spot : group.spots)
        {
            const cvl::Retouch::Box box = cvl::Retouch::changedBox(spot, image.img_size);
            group.saved.push_back({box, bufferFor(cvl::Retouch::savedSize(box))});
            changed.push_back(box);
        }
        for (const RepairedGroup::Saved & saved : group.saved)
            m_retouch.save(image, saved.box, *saved.pixels);
        m_retouch.repair(image, group.spots, original.stored_black);
        original.repaired.push_back(std::move(group));
    }
    if (changed.empty())
        return;
    original.measured_light.reset();
    original.light_base.reset();
    updateHalves(photo, changed);
}

napalm::Buffer * NapalmGpu::numbersWith(const std::array<float, 4> & white) const
{
    for (const UploadedBuffer * numbers : {&m_camera_white, &m_uncut_white})
        if (numbers->buffer && std::ranges::equal(white, std::span(numbers->values).first(4)))
            return numbers->buffer.get();
    return nullptr;
}

void NapalmGpu::updateHalves(const GpuPhoto & photo, const std::vector<cvl::Retouch::Box> & changed)
{
    const NapalmPhoto & original = static_cast<const NapalmPhoto &>(photo);
    if (original.finished_halves == 0)
        return;
    napalm::Buffer * const white = numbersWith(original.halves_white);
    if (!white)
    {
        original.finished_halves = 0;
        return;
    }
    for (const cvl::Retouch::Box & box : changed)
    {
        int32_t left = box.left, top = box.top, right = box.left + box.width - 1, bottom = box.top + box.height - 1;
        for (size_t i = 0; i < original.finished_halves; ++i)
        {
            left /= 2, top /= 2, right /= 2, bottom /= 2;
            m_colour.halfSize(i == 0 ? original.image.get() : original.halves[i - 1].get(), original.halves[i].get(),
                white, {left, top, 0}, {right - left + 1, bottom - top + 1});
        }
    }
}

const napalm::Img & NapalmGpu::sourceImage(const GpuPhoto & photo, const RenderSetup & setup)
{
    const NapalmPhoto & original = static_cast<const NapalmPhoto &>(photo);
    if (setup.halvings == 0)
        return *original.image;
    const UploadedBuffer & white = setup.local && setup.local->movesWhite() ? m_uncut_white : m_camera_white;
    if (!std::ranges::equal(original.halves_white, std::span(white.values).first(4)))
    {
        original.finished_halves = 0;
        std::ranges::copy_n(white.values.begin(), 4, original.halves_white.begin());
    }
    const size_t needed = size_t(setup.halvings);
    for (size_t & i = original.finished_halves; i < needed; ++i)
    {
        const napalm::Img & larger = i == 0 ? *original.image : *original.halves[i - 1];
        if (original.halves.size() == i)
            original.halves.push_back(createImage(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_UNORM_INT16,
                (larger.img_size.x + 1) / 2, (larger.img_size.y + 1) / 2));
        m_colour.halfSize(&larger, original.halves[i].get(), white.buffer.get());
    }
    return *original.halves[needed - 1];
}

const napalm::Img & NapalmGpu::lightBase(const GpuPhoto & photo, float exposure)
{
    const NapalmPhoto & original = static_cast<const NapalmPhoto &>(photo);
    if (!original.measured_light)
        original.measured_light = m_light_base.measure(*original.image, baseScales(demosaicMultipliers(original.info), original.scales()),
            original.detail.highlights ? std::numeric_limits<float>::max() : 1.0f, original.stored_black);
    if (!original.light_base || original.light_base_exposure != exposure)
    {
        original.light_base = m_light_base.calculate(*original.measured_light, exposure);
        original.light_base_exposure = exposure;
    }
    return *original.light_base;
}

NapalmGpu::ImgPtr NapalmGpu::createImage(napalm::ImgChannelFormat channels, napalm::DataType type, int32_t width,
    int32_t height) const
{
    return ImgPtr(m_context->createImg(napalm::ImgFormat(channels, type), napalm::ImgRegion(width, height)));
}

NapalmGpu::Stages & NapalmGpu::stages(int32_t width, int32_t rows)
{
    const auto fits = [&](const Stages & images) { return images.colour && images.colour->img_size == napalm::ImgRegion(width, rows); };
    if (!fits(m_stages.front()))
        std::swap(m_stages.front(), m_stages.back());
    Stages & images = m_stages.front();
    if (!fits(images))
    {
        images = {};
        images.colour = createImage(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_FLOAT, width, rows);
    }
    return images;
}

napalm::Img & NapalmGpu::toneImage(int32_t width, int32_t rows)
{
    ImgPtr & image = stages(width, rows).tone;
    if (!image)
        image = createImage(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_FLOAT, width, rows);
    return *image;
}

void NapalmGpu::upload(UploadedTable & target, const std::optional<HueSatTable> & table)
{
    if (target.values == table)
        return;
    target = {};
    if (table)
    {
        target.image.reset(m_context->createImg(
            napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_RGBA, napalm::DATA_TYPE_FLOAT, napalm::IMAGE_TYPE_IMAGE3D),
            napalm::ImgRegion(table->saturations, table->hues, table->values)));
        target.image->write(table->deltas.data());
    }
    target.values = table;
}

void NapalmGpu::upload(UploadedCurve & target, const std::vector<float> & curve)
{
    if (target.values == curve)
        return;
    target = {};
    if (!curve.empty())
    {
        target.image.reset(m_context->createImg(
            napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_R, napalm::DATA_TYPE_FLOAT, napalm::IMAGE_TYPE_IMAGE1D),
            napalm::ImgRegion(int32_t(curve.size()))));
        target.image->write(curve.data());
    }
    target.values = curve;
}

void NapalmGpu::upload(UploadedBuffer & target, std::span<const float> values)
{
    if (std::ranges::equal(target.values, values))
        return;
    target = {};
    if (!values.empty())
    {
        target.buffer.reset(m_context->createBuffer(values.size_bytes(), napalm::MEM_FLAG_READ_ONLY));
        target.buffer->write(values.data());
    }
    target.values.assign(values.begin(), values.end());
}

void NapalmGpu::show(Stage stage, const napalm::Img & image, int32_t first_row) const
{
    if (!m_listener)
        return;
    m_context->finish(0);
    m_listener(stage, image, first_row);
}
}
