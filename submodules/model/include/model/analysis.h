#pragma once

#include <optional>
#include <Eigen/Dense>
#include "model/error.h"
#include "model/photo.h"

namespace model
{
struct PhotoFacts
{
    std::optional<Eigen::Vector3f> estimated_neutral; /// camera colour of white, for automatic white balance
    /// 0 to 100, for sorting photos of one camera. It rates the sharpest parts, and says nothing about the subject.
    std::optional<float> sharpness;
};

/// Reads photos and never edits. Calls block, so they belong on a worker.
class Analysis
{
public:
    virtual ~Analysis() = default;

    virtual Result<PhotoFacts> analyse(const PhotoId & photo) = 0;
};
}
