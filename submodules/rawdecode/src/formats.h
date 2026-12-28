#pragma once

#include "reader.h"

#include <span>
#include <string_view>

namespace rawdecode
{

class Format
{
public:
    virtual ~Format() {}
    virtual void decode(Reader & reader, uint16_t * mosaic) const = 0;
};

struct FormatType
{
    std::string_view extensions; /// in lower case, separated by spaces
    /// Returns null if the file is of another type; throws Error if it is recognised but unusable.
    std::unique_ptr<Format> (*open)(Reader & reader, Info & info);
};

/// In the order in which a file is tried.
std::span<const FormatType> formatTypes();

void setBayerPattern(Info & info, const std::array<uint8_t, 4> & pattern);
/// From the EXIF. False when it is not there.
bool readBayerPattern(Info & info, const Ifd & exif);
/// Of red, green in the row of red, green in the row of blue, and blue, as most makers store it. Needs the pattern.
void setBayerBlack(Info & info, const std::array<float, 4> & black);
void checkGeometry(const Info & info);
void setWhiteBalance(Info & info, double r, double g, double b);
void addPreset(Info & info, float temperature, double r, double g, double b);
void setMakerMatrix(Info & info, const std::vector<int64_t> & m);
/// For cameras that store no matrix. One that is not in the list gets the median of its maker, as approximate colours.
void setListedMatrix(Info & info);
/// Of Canon, or empty.
std::string canonStyleName(int64_t style);
void readCapture(Info & info, const Ifd & exif);
void addPreview(Info & info, Reader & reader, uint64_t offset, uint64_t size);

/// For descriptive tags: a damaged one counts as missing.
template <typename F>
auto optionalTag(F read) -> decltype(read())
{
    try
    {
        return read();
    }
    catch (const Error & e)
    {
        if (e.status() == Status::ReadFailed)
            throw;
        return decltype(read())();
    }
}

}
