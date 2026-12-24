#pragma once

#include <atomic>
#include <expected>
#include <optional>
#include <vector>
#include <Eigen/Dense>
#include <model/look_fit.h>
#include <model/photo.h>
#include "alignment.h"
#include "photo_planes.h"

namespace lookfit
{
/// The same places in the raw photo and in the picture of the camera, one per column and in random order.
struct Samples
{
    Eigen::Matrix3Xf camera; /// white-balanced, 1 is about the white level
    Eigen::Matrix3Xf picture; /// sRGB display values
};

struct PhotoSamples
{
    Samples fit;
    Samples test; /// from other parts of the photo
    std::vector<float> scene_key; /// small picture for finding photos of the same scene
};

/// Takes smooth and well exposed places from the middle of the picture. The raw photo is turned.
PhotoSamples drawSamples(const PicturePlanes & picture, const RawPlanes & raw, const Alignment & alignment);

struct PreparedPhoto
{
    model::PhotoId photo;
    PhotoSamples samples;
    std::optional<Eigen::Matrix3d> start_matrix; /// from the maker, where it is a good start
};

/// Reads, aligns and compares one photo.
std::expected<PreparedPhoto, model::SkipReason> preparePhoto(model::PhotoSource & source, const model::PhotoId & photo,
    const model::LookRequest & request, const std::atomic<bool> & stop);
}
