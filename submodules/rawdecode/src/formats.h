#pragma once

#include "reader.h"

namespace rawdecode
{

class Format
{
public:
    virtual ~Format() {}
    virtual void decode(Reader & reader, uint16_t * mosaic) const = 0;
};

/// Return null if the file is of another type; throw Error if it is recognised but unusable.
std::unique_ptr<Format> openArw(Reader & reader, Info & info);
std::unique_ptr<Format> openCr2(Reader & reader, Info & info);
std::unique_ptr<Format> openOrf(Reader & reader, Info & info);

void checkGeometry(const Info & info);
void setWhiteBalance(Info & info, double r, double g, double b);
void addPreset(Info & info, float temperature, double r, double g, double b);
void setMakerMatrix(Info & info, const std::vector<int64_t> & m);
void addPreview(Info & info, Reader & reader, uint64_t offset, uint64_t size);

/// For descriptive tags: a damaged one counts as missing.
template <typename F>
std::string optionalText(F read)
{
    try
    {
        return read();
    }
    catch (const Error & e)
    {
        if (e.status() == Status::ReadFailed)
            throw;
        return {};
    }
}

}
