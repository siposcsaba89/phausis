#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <random>
#include <vector>
#include <Eigen/Dense>
#include <color/srgb.h>
#include <model/photo.h>

/// Patches of plain random colours with soft edges. Coordinates are 0 to 1 of the width.
class SyntheticScene
{
public:
    explicit SyntheticScene(unsigned seed, float brightness = 0.6f)
    {
        std::mt19937 random(seed);
        const auto unit = [&] { return float(random()) / 4294967296.0f; };
        for (auto & patch : m_patches)
        {
            const float level = brightness * std::pow(0.03f, unit());
            patch = level * Eigen::Vector3f(0.4f + unit(), 0.4f + unit(), 0.4f + unit()) / 1.4f;
        }
    }

    /// Linear sRGB.
    Eigen::Vector3f operator()(double x, double y) const
    {
        const double u = std::clamp(x, 0.0, 1.0) * (SIDE - 2) + 0.3 * std::sin(y * 40.0) + 0.3;
        const double v = std::clamp(y, 0.0, 1.0) * (SIDE - 2) + 0.3 * std::sin(x * 40.0) + 0.3;
        const int column = std::clamp(int(u), 0, SIDE - 2), row = std::clamp(int(v), 0, SIDE - 2);
        const float a = edge(u - column), b = edge(v - row);
        const auto patch = [&](int c, int r) -> const Eigen::Vector3f & { return m_patches[r * SIDE + c]; };
        return (patch(column, row) * (1.0f - a) + patch(column + 1, row) * a) * (1.0f - b) +
            (patch(column, row + 1) * (1.0f - a) + patch(column + 1, row + 1) * a) * b;
    }
private:
    static constexpr int SIDE = 32;

    static float edge(double part) { return std::clamp(float(part - 0.45) * 10.0f, 0.0f, 1.0f); }

    std::array<Eigen::Vector3f, SIDE * SIDE> m_patches;
};

inline Eigen::Matrix3f cameraMatrix()
{
    Eigen::Matrix3f matrix;
    matrix << 1.6f, -0.45f, -0.15f, -0.2f, 1.5f, -0.3f, 0.05f, -0.5f, 1.45f;
    return matrix;
}

using Look = std::function<Eigen::Vector3f(const Eigen::Vector3f & linear)>;

inline Eigen::Vector3f contrastLook(const Eigen::Vector3f & linear)
{
    return linear.unaryExpr([](float v) {
        const float s = color::srgbEncode(v);
        return s * s * (3.0f - 2.0f * s) * 0.6f + s * 0.4f;
    });
}

/// A photo of 2400 x 1600 samples with a picture of half the size.
struct SyntheticPhoto
{
    static constexpr int WIDTH = 2400;
    static constexpr int HEIGHT = 1600;

    SyntheticPhoto(const SyntheticScene & scene, const Look & look, float gain, const SyntheticScene * shown = nullptr)
    {
        const Eigen::Vector3f neutral(0.5f, 1.0f, 0.7f);
        info.as_shot_neutral = neutral;
        info.metadata.model = "Test";
        info.own_profiles.emplace_back();
        info.has_camera_previews = true;
        info.preview_colours = model::PreviewColours::Srgb;
        info.sensor.size = {WIDTH, HEIGHT};
        info.sensor.mosaic.pattern = color::MosaicInfo::PATTERN_GRBG;
        info.sensor.mosaic.data_format = color::SampleType::UInt16;
        info.sensor.linearization.black_level = 500.0f;
        info.sensor.linearization.white_level = 15500.0f;
        info.sensor.linearization.active_area = color::Rect2i(0, 0, WIDTH, HEIGHT);

        const Eigen::Matrix3f to_camera = neutral.asDiagonal() * cameraMatrix().inverse();
        samples.resize(size_t(WIDTH) * HEIGHT * sizeof(uint16_t));
        auto * sample = reinterpret_cast<uint16_t *>(samples.data());
        for (int y = 0; y < HEIGHT; ++y)
            for (int x = 0; x < WIDTH; ++x)
            {
                const int colour = y % 2 == 0 ? (x % 2 == 0 ? 1 : 0) : (x % 2 == 0 ? 2 : 1);
                const float value = to_camera.row(colour) * scene((x + 0.5) / WIDTH, (y + 0.5) / WIDTH);
                *sample++ = uint16_t(std::clamp(500.0f + 15000.0f * value, 0.0f, 15500.0f));
            }

        preview.size = {WIDTH / 2, HEIGHT / 2};
        for (int y = 0; y < preview.size.height; ++y)
            for (int x = 0; x < preview.size.width; ++x)
                for (float v : look(gain * (shown ? *shown : scene)((x + 0.5) * 2 / WIDTH, (y + 0.5) * 2 / WIDTH)))
                    preview.pixels.push_back(std::byte(std::clamp(int(std::lround(255.0f * v)), 0, 255)));
    }

    model::PhotoInfo info;
    std::vector<std::byte> samples;
    model::Image preview;
};

class SyntheticSource : public model::PhotoSource
{
public:
    model::Result<model::PhotoInfo> readInfo(const model::PhotoId & photo) override { return photos.at(photo).info; }
    model::Result<std::vector<std::byte>> readSensorData(const model::PhotoId & photo) override { return photos.at(photo).samples; }
    model::Result<model::Image> readPreview(const model::PhotoId & photo, int32_t) override { return photos.at(photo).preview; }

    std::map<model::PhotoId, SyntheticPhoto> photos;
};
