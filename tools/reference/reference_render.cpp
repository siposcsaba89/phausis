#include <CVLight/convert.h>
#include <CVLight/cv_light.h>
#include <CVLight/hue_sat_map_correction.h>
#include <CVLight/rgb_linearize.h>
#include <CVLight/tone_mapping.h>
#include <plengine/cmd_histogram.h>
#include <plengine/debayer.h>
#include <plengine/hsv_correction.h>
#include <plengine/tone_mapping.h>
#include <rawio/photo_files.h>
#include <rawio/profile_files.h>

#include <cstdio>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace
{
typedef std::unique_ptr<napalm::Img> ImgPtr;
typedef std::unique_ptr<napalm::Buffer> BufferPtr;

const int PREVIEW_WIDTH = 900;
const napalm::DataType U16 = napalm::DATA_TYPE_UNORM_INT16;
const napalm::DataType F32 = napalm::DATA_TYPE_FLOAT;

template <typename T> struct NpyType;
template <> struct NpyType<uint8_t> { static const char * name() { return "|u1"; } };
template <> struct NpyType<uint16_t> { static const char * name() { return "<u2"; } };
template <> struct NpyType<uint32_t> { static const char * name() { return "<u4"; } };
template <> struct NpyType<float> { static const char * name() { return "<f4"; } };

template <typename T>
void saveArray(const std::string & file, const std::vector<T> & data, const std::vector<int> & shape)
{
    std::string header = std::string("{'descr': '") + NpyType<T>::name() + "', 'fortran_order': False, 'shape': (";
    size_t count = 1;
    for (int s : shape)
    {
        header += std::to_string(s) + ", ";
        count *= size_t(s);
    }
    header += "), }";
    if (count != data.size())
        throw std::runtime_error("wrong array size: " + file);
    header.resize((10 + header.size() + 1 + 63) / 64 * 64 - 10 - 1, ' ');
    header += '\n';
    const uint16_t header_size = uint16_t(header.size());
    std::ofstream out(file, std::ios::binary);
    out.write("\x93NUMPY\x01\x00", 8);
    out.write(reinterpret_cast<const char *>(&header_size), 2);
    out.write(header.data(), header.size());
    out.write(reinterpret_cast<const char *>(data.data()), data.size() * sizeof(T));
    out.close();
    if (!out)
        throw std::runtime_error("cannot write " + file);
}

template <typename T>
void saveImage(const std::string & file, const napalm::Img & img, int channels, int kept)
{
    const size_t pixels = size_t(img.img_size.x) * img.img_size.y;
    std::vector<T> data(pixels * channels);
    img.read(data.data(), napalm::SYNC_MODE_BLOCKING);
    if (kept != channels)
    {
        for (size_t i = 0; i < pixels; ++i)
            for (int c = 0; c < kept; ++c)
                data[i * kept + c] = data[i * channels + c];
        data.resize(pixels * kept);
    }
    saveArray(file, data, {img.img_size.y, img.img_size.x, kept});
}

ImgPtr makeImage(napalm::Context & ctx, napalm::ImgChannelFormat channels, napalm::DataType type,
                 const napalm::ImgRegion & size, const void * data = nullptr,
                 napalm::ImageType kind = napalm::IMAGE_TYPE_IMAGE2D)
{
    ImgPtr img(ctx.createImg(napalm::ImgFormat(channels, type, kind), size, napalm::MEM_FLAG_READ_WRITE));
    if (data)
        img->write(data, napalm::SYNC_MODE_BLOCKING);
    return img;
}

template <typename T>
BufferPtr makeBuffer(napalm::Context & ctx, const std::vector<T> & data)
{
    BufferPtr buffer(ctx.createBuffer(data.size() * sizeof(T), napalm::MEM_FLAG_READ_WRITE));
    buffer->write(data.data(), napalm::SYNC_MODE_BLOCKING);
    return buffer;
}

void saveRgb8(napalm::Context & ctx, const std::string & file, const napalm::Img & img)
{
    const int w = img.img_size.x, h = img.img_size.y;
    std::vector<uint8_t> data(size_t(w) * h * 3);
    BufferPtr buffer(ctx.createBuffer(data.size(), napalm::MEM_FLAG_READ_WRITE));
    cvl::Convert(ctx).convertToBuffer(img, *buffer, cvl::CONVERT_IMG_TO_BUFFER_RGB8);
    buffer->read(data.data(), napalm::SYNC_MODE_BLOCKING);
    saveArray(file, data, {h, w, 3});
}

void saveHistogram(napalm::Context & ctx, const std::string & file, pl::cmd::ImgOperand & img)
{
    pl::cmd::Histogram histogram(ctx);
    histogram.setInOut(&img, nullptr);
    histogram.execute();
    std::vector<uint32_t> bins(3 * 256);
    histogram.getHistogram()->read(bins.data(), 0, bins.size() * sizeof(uint32_t), napalm::SYNC_MODE_BLOCKING);
    saveArray(file, bins, {3, 256});
}

struct Edit
{
    std::string name;
    std::function<void(color::ColorParameters &)> apply;
};

std::vector<Edit> edits()
{
    return {
        {"default", [](color::ColorParameters &) {}},
        {"exposure_up", [](color::ColorParameters & p) { p.exposure = 1.0f; }},
        {"exposure_down", [](color::ColorParameters & p) { p.exposure = -1.5f; }},
        {"shadows", [](color::ColorParameters & p) { p.shadows = 40.0f; }},
        {"curve", [](color::ColorParameters & p) {
             p.tone_control_points = {{0.0f, 0.0f}, {0.25f, 0.15f}, {0.7f, 0.85f}, {1.0f, 1.0f}};
         }},
        {"white_balance", [](color::ColorParameters & p) { p.color_temprature.setTempTint(3500.0f, 15.0f); }},
    };
}

template <typename T, typename E>
T valueOf(std::expected<T, E> result)
{
    if (result)
        return std::move(*result);
    if constexpr (std::is_same_v<E, model::Error>)
        throw std::runtime_error(result.error().message);
    else
        throw std::runtime_error(result.error());
}

color::CameraProfile findLook(const color::ProfileStore & profiles, const model::PhotoInfo & photo)
{
    for (const color::ProfileInfo & profile : profiles.list(photo.metadata.model))
        if (profile.camera_default)
            return valueOf(profiles.build(profile.id, photo.own_profiles[0]));
    throw std::runtime_error("no camera look for " + photo.metadata.model);
}

void renderPhoto(napalm::Context & ctx, const std::string & out, const std::string & photo,
                 const color::ProfileStore & profiles)
{
    rawio::PhotoFiles files;
    const model::PhotoInfo info = valueOf(files.readInfo({photo}));
    const std::vector<std::byte> samples = valueOf(files.readSensorData({photo}));
    const model::SensorInfo & raw = info.sensor;
    if (raw.mosaic.data_format != color::SampleType::UInt16)
        throw std::runtime_error("only 16-bit raw data is supported: " + photo);

    const color::Rect2i & area = raw.linearization.active_area;
    const napalm::ImgRegion full(area.w, area.h);
    const napalm::ImgRegion preview(PREVIEW_WIDTH, PREVIEW_WIDTH * area.h / area.w);

    pl::cmd::ImgOperand mosaic, demosaiced;
    mosaic.d_img = makeImage(ctx, napalm::IMG_CHANNEL_FORMAT_R, U16, {raw.size.width, raw.size.height}, samples.data());
    demosaiced.d_img = makeImage(ctx, napalm::IMG_CHANNEL_FORMAT_RGBA, U16, full);
    ImgPtr linear = makeImage(ctx, napalm::IMG_CHANNEL_FORMAT_R, U16, full);
    pl::cmd::Debayer debayer(ctx);
    debayer.getParams().init(ctx, raw.linearization, raw.mosaic);
    debayer.setInOut(&mosaic, &demosaiced);
    debayer.setLinearizedImage(linear.get());
    debayer.execute();
    ctx.finish(0);
    saveImage<uint16_t>(out + "linear.npy", *linear, 1, 1);
    saveImage<uint16_t>(out + "demosaic.npy", *demosaiced.d_img, 4, 3);

    std::vector<std::pair<std::string, color::CameraProfile>> variants(1, {"builtin", info.own_profiles[0]});
    const color::CameraProfile look = findLook(profiles, info);
    variants.push_back({"look", look});

    pl::cmd::HSVCorrection colour(ctx);
    pl::cmd::ToneMapping tone(ctx);
    tone.getParams().init(ctx);
    const auto render = [&](const color::CameraProfile & profile, const Edit & edit, const napalm::ImgRegion & size,
                            pl::cmd::ImgOperand & stage, pl::cmd::ImgOperand & result) {
        color::UserCameraProfile user;
        user.color_params.color_temprature = color::asShotWhiteBalance(info.as_shot_neutral, profile);
        user.color_params.gain = info.gain;
        user.color_params.shadow_scale = info.shadow_scale;
        edit.apply(user.color_params);
        user.updateCameraProfile(profile);

        Eigen::Matrix3f to_sensor = Eigen::Matrix3f::Identity();
        to_sensor(0, 0) = full.x / float(size.x);
        to_sensor(1, 1) = full.y / float(size.y);
        colour.getParams().initRawMatrices(ctx, to_sensor, profile);
        colour.getParams().update(ctx, profile, user);
        tone.getParams().update(ctx, user);
        colour.setInOut(&demosaiced, &stage);
        tone.setInOut(&stage, &result);
        colour.execute();
        ctx.finish(0);
        tone.execute();
        ctx.finish(0);
    };

    pl::cmd::ImgOperand stage, result;
    stage.d_img = makeImage(ctx, napalm::IMG_CHANNEL_FORMAT_RGBA, F32, preview);
    result.d_img = makeImage(ctx, napalm::IMG_CHANNEL_FORMAT_RGBA, F32, preview);
    for (const auto & variant : variants)
    {
        for (const Edit & edit : edits())
        {
            const std::string name = out + "preview_" + variant.first + "_" + edit.name;
            render(variant.second, edit, preview, stage, result);
            saveImage<float>(name + ".npy", *result.d_img, 4, 3);
            if (edit.name == "default")
            {
                saveImage<float>(name + "_colour.npy", *stage.d_img, 4, 3);
                saveHistogram(ctx, name + "_histogram.npy", result);
            }
        }
    }

    stage.d_img = makeImage(ctx, napalm::IMG_CHANNEL_FORMAT_RGBA, U16, full);
    result.d_img = makeImage(ctx, napalm::IMG_CHANNEL_FORMAT_RGBA, U16, full);
    render(look, edits()[0], full, stage, result);
    saveImage<uint16_t>(out + "export_look.npy", *result.d_img, 4, 3);
    saveRgb8(ctx, out + "export_look_rgb8.npy", *result.d_img);
}

std::vector<uint16_t> randomValues(std::mt19937 & random, size_t count)
{
    std::vector<uint16_t> values(count);
    for (uint16_t & v : values)
        v = uint16_t(random() >> 16);
    return values;
}

std::vector<uint16_t> testMosaic(std::mt19937 & random, int w, int h)
{
    std::vector<uint16_t> values(size_t(w) * h);
    for (int y = 0; y < h; ++y)
    {
        for (int x = 0; x < w; ++x)
        {
            const bool stripe = (x / 3 + y / 7) % 2 == 0;
            const int value = x * 40000 / w + y * 9000 / h + (stripe ? 14000 : 0) + int(random() % 1500);
            values[size_t(y) * w + x] = uint16_t(std::min(value, 65535));
        }
    }
    return values;
}

std::vector<uint16_t> testColours(std::mt19937 & random, int w, int h)
{
    std::vector<uint16_t> values = randomValues(random, size_t(w) * h * 4);
    for (int x = 0; x < w; ++x)
    {
        const uint16_t grey = uint16_t(x * 65535 / (w - 1));
        for (int c = 0; c < 3; ++c)
        {
            values[size_t(x) * 4 + c] = grey;
            values[size_t(w + x) * 4 + c] = 65535;
            values[size_t(2 * w + x) * 4 + c] = 0;
            values[size_t(3 * w + x) * 4 + c] = c == x % 3 ? 65535 : 0;
        }
    }
    return values;
}

ImgPtr testTable(napalm::Context & ctx, std::mt19937 & random, int hues, int saturations, int values)
{
    std::vector<float> table;
    for (int i = 0; i < hues * saturations * values; ++i)
    {
        table.push_back(float(random() % 1000) * 0.04f - 20.0f);
        table.push_back(0.7f + float(random() % 1000) * 0.0006f);
        table.push_back(0.8f + float(random() % 1000) * 0.0004f);
        table.push_back(0.0f);
    }
    return makeImage(ctx, napalm::IMG_CHANNEL_FORMAT_RGBA, F32, {saturations, hues, values}, table.data(),
                     napalm::IMAGE_TYPE_IMAGE3D);
}

ImgPtr testCurve(napalm::Context & ctx, int size, float power)
{
    std::vector<float> curve(size);
    for (int i = 0; i < size; ++i)
        curve[i] = std::pow(i / (size - 1.0f), power);
    return makeImage(ctx, napalm::IMG_CHANNEL_FORMAT_R, F32, {size}, curve.data(), napalm::IMAGE_TYPE_IMAGE1D);
}

void renderSynthetic(napalm::Context & ctx, const std::string & out)
{
    std::mt19937 random(20261223);
    const int w = 203, h = 149;
    const napalm::ImgRegion size(w, h);

    cvl::RGBLinearize raw(ctx);
    color::LinearizationInfo levels;
    levels.black_level = 511.0f;
    levels.white_level = 11892.0f;
    levels.active_area = color::Rect2i(7, 5, w, h);
    std::vector<uint16_t> codes = randomValues(random, size_t(w + 20) * (h + 20));
    for (uint16_t & code : codes)
        code = uint16_t(code >> 2);
    ImgPtr sensor = makeImage(ctx, napalm::IMG_CHANNEL_FORMAT_R, U16, {w + 20, h + 20}, codes.data());
    ImgPtr linear = makeImage(ctx, napalm::IMG_CHANNEL_FORMAT_R, U16, size);
    raw.linearize(sensor.get(), linear.get(), levels);
    saveImage<uint16_t>(out + "linearize.npy", *linear, 1, 1);
    for (int i = 0; i < 16000; ++i)
        levels.linearization_table.push_back(uint16_t(double(i) * i / 16000.0));
    BufferPtr table = makeBuffer(ctx, levels.linearization_table);
    raw.linearize(sensor.get(), linear.get(), levels, table.get());
    saveImage<uint16_t>(out + "linearize_table.npy", *linear, 1, 1);

    const std::vector<uint16_t> mosaic_values = testMosaic(random, w, h);
    ImgPtr mosaic = makeImage(ctx, napalm::IMG_CHANNEL_FORMAT_R, U16, size, mosaic_values.data());
    ImgPtr rgb = makeImage(ctx, napalm::IMG_CHANNEL_FORMAT_RGBA, U16, size);
    for (int pattern = 0; pattern < 4; ++pattern)
    {
        color::MosaicInfo info;
        info.data_format = color::SampleType::UInt16;
        info.pattern = color::MosaicInfo::Pattern(pattern);
        raw.demosaic(mosaic.get(), rgb.get(), info);
        saveImage<uint16_t>(out + "demosaic_" + std::to_string(pattern) + ".npy", *rgb, 4, 3);
    }

    const std::vector<uint16_t> colour_values = testColours(random, w, h);
    ImgPtr colours = makeImage(ctx, napalm::IMG_CHANNEL_FORMAT_RGBA, U16, size, colour_values.data());
    BufferPtr matrix = makeBuffer<float>(ctx, {1.3f, -0.2f, 0.05f, 0.1f, 1.0f, -0.05f, 0.02f, -0.15f, 1.2f});
    BufferPtr same_size = makeBuffer<float>(ctx, {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f});
    BufferPtr smaller = makeBuffer<float>(ctx, {2.3f, 0.0f, 3.0f, 0.0f, 2.3f, 1.5f, 0.0f, 0.0f, 1.0f});
    ImgPtr flat_table = testTable(ctx, random, 24, 9, 1);
    ImgPtr deep_table = testTable(ctx, random, 12, 5, 4);
    ImgPtr stage = makeImage(ctx, napalm::IMG_CHANNEL_FORMAT_RGBA, F32, size);
    cvl::HSVCorrection colour(ctx);
    const auto correct = [&](const char * name, napalm::Buffer * position, const napalm::Img * map, const napalm::Img * look) {
        colour(colours.get(), stage.get(), matrix.get(), position, map, 0.8f, 0.01f, 0.01f, look);
        saveImage<float>(out + name + ".npy", *stage, 4, 3);
    };
    correct("colour_map_and_look", same_size.get(), flat_table.get(), deep_table.get());
    correct("colour_look", same_size.get(), nullptr, deep_table.get());
    correct("colour_map", same_size.get(), flat_table.get(), nullptr);
    correct("colour_plain_smaller", smaller.get(), nullptr, nullptr);
    correct("colour_plain", same_size.get(), nullptr, nullptr);

    ImgPtr result = makeImage(ctx, napalm::IMG_CHANNEL_FORMAT_RGBA, F32, size);
    ImgPtr curve = testCurve(ctx, 1025, 0.6f);
    ImgPtr look_curve = testCurve(ctx, 1024, 0.9f);
    const color::CameraLook defaults;
    std::vector<float> look_stage(defaults.stage.begin(), defaults.stage.end());
    look_stage[3] = 1.1f;
    look_stage[4] = 0.08f;
    for (int i = 0; i < color::CameraLook::SATURATION_KNOTS; ++i)
        look_stage[13 + i] = 0.8f + 0.1f * i;
    BufferPtr look = makeBuffer(ctx, look_stage);
    cvl::ToneMapping tone(ctx);
    const std::vector<std::pair<std::string, float>> exposures = {{"zero", 0.0f}, {"down", -1.5f}, {"up", 1.0f}};
    for (const auto & exposure : exposures)
    {
        tone(stage.get(), result.get(), exposure.second, curve.get(), matrix.get());
        saveImage<float>(out + "tone_" + exposure.first + ".npy", *result, 4, 3);
        tone.applyLook(stage.get(), result.get(), exposure.second, look_curve.get(), look.get(), curve.get(), matrix.get());
        saveImage<float>(out + "tone_look_" + exposure.first + ".npy", *result, 4, 3);
    }

    saveRgb8(ctx, out + "rgb8.npy", *result);
    pl::cmd::ImgOperand histogram_input;
    histogram_input.d_img = std::move(result);
    saveHistogram(ctx, out + "histogram.npy", histogram_input);
}
}

int main(int argc, char ** argv)
{
    if (argc < 5 || (argc - 5) % 2 != 0)
    {
        std::puts("usage: reference_render <platform> <device> <out_dir/> <profiles_dir> [<name> <raw_file>]...\n"
                  "The directories <out_dir>/synthetic and <out_dir>/<name> must exist.");
        return 2;
    }
    try
    {
        std::unique_ptr<napalm::Context, void (*)(napalm::Context *)> ctx(
            napalm::createContext("OpenCL", {.device = napalm::DeviceId{std::atoi(argv[1]), std::atoi(argv[2])}, .cache_folder = {}}),
            [](napalm::Context * c) { napalm::destroyContext(c); });
        const napalm::DeviceInfo & device = ctx->getDevice();
        std::cout << "Selected platform vendor: " << device.platform_vendor << " " << device.platform_version << "\n"
                  << "Selected device name: " << device.name << std::endl;
        const std::string out = std::string(argv[3]) + "/";
        const std::filesystem::path profile_folder = argv[4];
        const rawio::ProfileFiles profiles = rawio::readProfileFiles({&profile_folder, 1});
        for (const std::string & problem : profiles.problems)
            std::cerr << problem << std::endl;
        renderSynthetic(*ctx, out + "synthetic/");
        for (int i = 5; i < argc; i += 2)
        {
            renderPhoto(*ctx, out + argv[i] + "/", argv[i + 1], *profiles.store);
            std::cout << "rendered " << argv[i] << std::endl;
        }
    }
    catch (const std::exception & e)
    {
        std::cerr << "failed: " << e.what() << std::endl;
        return 1;
    }
    return 0;
}
