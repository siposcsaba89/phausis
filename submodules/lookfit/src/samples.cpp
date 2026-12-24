#include "samples.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <random>
#include <color/srgb.h>

namespace lookfit
{
namespace
{
const size_t MAX_SAMPLES = 6000;
const size_t SMOOTHEST = 4000;
const float SMOOTH = 0.02f;
const float DARKEST = 6.0f / 255.0f;
const float BRIGHTEST = 249.0f / 255.0f;
const int BLOCK = 32;
const model::Size KEY_SIZE{64, 48};

Plane halfWarped(const Plane & plane, const Alignment & alignment)
{
    Plane result({alignment.size.width / 2, alignment.size.height / 2});
    for (int y = 0; y < result.size.height; ++y)
        for (int x = 0; x < result.size.width; ++x)
        {
            float sum = 0.0f;
            for (int i = 0; i < 4; ++i)
            {
                const Eigen::Vector2d place = alignment({x * 2.0 + i % 2, y * 2.0 + i / 2});
                sum += plane.at(place.x(), place.y());
            }
            result.row(y)[x] = sum / 4.0f;
        }
    return result;
}

std::vector<float> sceneKey(const std::array<Plane, 3> & display)
{
    std::vector<float> key = reduce(luminance(display), KEY_SIZE).values;
    Eigen::Map<Eigen::ArrayXf> values(key.data(), Eigen::Index(key.size()));
    values -= values.mean();
    values /= std::sqrt(values.square().mean()) + 1e-6f;
    return key;
}

/// Every run draws the same ones.
Samples draw(std::vector<int> places, const std::array<Plane, 3> & camera, const std::array<Plane, 3> & picture)
{
    std::mt19937 random(0);
    const size_t count = std::min(MAX_SAMPLES, places.size());
    Samples samples{Eigen::Matrix3Xf(3, count), Eigen::Matrix3Xf(3, count)};
    for (size_t i = 0; i < count; ++i)
    {
        std::swap(places[i], places[i + random() % (places.size() - i)]);
        for (int c = 0; c < 3; ++c)
        {
            samples.camera(c, i) = camera[c].values[places[i]];
            samples.picture(c, i) = picture[c].values[places[i]];
        }
    }
    return samples;
}
}

PhotoSamples drawSamples(const PicturePlanes & picture, const RawPlanes & raw, const Alignment & alignment)
{
    std::array<Plane, 3> camera, display;
    for (int c = 0; c < 3; ++c)
    {
        camera[c] = halfWarped(raw.colours[c], alignment);
        display[c] = halved(picture.linear[c]);
        for (float & value : display[c].values)
            value = color::srgbEncode(value);
    }
    const Plane clipped = halfWarped(raw.clipped, alignment);
    const Plane texture = halved(picture.texture);

    const model::Size size = texture.size;
    std::vector<int> places;
    std::vector<float> textures;
    for (int y = 0; y < size.height; ++y)
        for (int x = 0; x < size.width; ++x)
        {
            const int i = y * size.width + x;
            const auto [darkest, brightest] = std::minmax({display[0].values[i], display[1].values[i], display[2].values[i]});
            if (std::abs(x - size.width / 2.0) < 0.4 * size.width && std::abs(y - size.height / 2.0) < 0.4 * size.height &&
                clipped.values[i] < 0.01f && darkest > DARKEST && brightest < BRIGHTEST &&
                std::min({camera[0].values[i], camera[1].values[i], camera[2].values[i]}) > 0.0f)
            {
                places.push_back(i);
                textures.push_back(texture.values[i]);
            }
        }

    float limit = SMOOTH;
    if (!textures.empty())
    {
        const auto last = textures.begin() + std::min(SMOOTHEST, textures.size() - 1);
        std::ranges::nth_element(textures, last);
        limit = std::max(limit, *last);
    }
    std::vector<int> fit, test;
    for (const int i : places)
        if (texture.values[i] <= limit)
            ((i / size.width / BLOCK + i % size.width / BLOCK) % 2 == 0 ? fit : test).push_back(i);
    return {draw(std::move(fit), camera, display), draw(std::move(test), camera, display), sceneKey(display)};
}
}
