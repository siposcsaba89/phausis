#pragma once

#include <optional>
#include <string>
#include <vector>
#include <dng_host.h>
#include <dng_ifd.h>
#include <dng_negative.h>
#include <color/gain_map.h>
#include <color/sensor.h>
#include <model/photo.h>

namespace rawio
{
/// Leaves out opcodes that the DNG SDK does not know, instead of refusing the file.
class DngHost : public dng_host
{
public:
    void ApplyOpcodeList(dng_opcode_list & list, dng_negative & negative, AutoPtr<dng_image> & image) override;
};

struct DngCorrections
{
    model::LensInfo lens;
    std::optional<color::GainMap> gains;
    std::vector<std::string> not_applied;
};

/// From the three opcode lists. Of a photo with finished colours the DNG SDK applies the first two itself, when it reads the pixels.
DngCorrections readCorrections(dng_host & host, dng_stream & stream, const dng_ifd & raw, const dng_negative & negative,
    color::MosaicInfo::Pattern pattern, const Eigen::Vector2i & size);
}
