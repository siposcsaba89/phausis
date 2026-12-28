#include "rawdecode/rawdecode_c.h"
#include <rawdecode/file_source.h>

#include <algorithm>
#include <cstring>
#include <new>

struct rawdecode_file
{
    rawdecode::RawFile raw;
};

namespace
{
const int ERROR_ARGUMENT = int(rawdecode::Status::OpenFailed);

void copyText(const std::string & s, char (&out)[64])
{
    const size_t n = std::min(s.size(), sizeof(out) - 1);
    std::memcpy(out, s.data(), n);
    out[n] = 0;
}
}

const char * rawdecode_extensions(void)
{
    static const std::string all = rawdecode::extensions();
    return all.c_str();
}

int rawdecode_open(const char * path, rawdecode_file ** file)
{
    if (!path || !file)
        return ERROR_ARGUMENT;
    *file = nullptr;
    try
    {
        *file = new rawdecode_file();
        return int((*file)->raw.open(rawdecode::openSource(path)));
    }
    catch (const std::bad_alloc &)
    {
        return ERROR_ARGUMENT;
    }
}

int rawdecode_get_info(const rawdecode_file * file, rawdecode_info * out)
{
    if (!file || !out)
        return ERROR_ARGUMENT;
    const rawdecode::Info & info = file->raw.info();
    copyText(info.make, out->make);
    copyText(info.model, out->model);
    out->width = info.width;
    out->height = info.height;
    out->orientation = info.orientation;
    out->crop[0] = info.crop.x;
    out->crop[1] = info.crop.y;
    out->crop[2] = info.crop.width;
    out->crop[3] = info.crop.height;
    out->cfa_size = info.cfa_size;
    std::copy(info.cfa.begin(), info.cfa.end(), out->cfa);
    std::copy(info.black.begin(), info.black.end(), out->black);
    out->white = info.white;
    out->baseline_exposure = info.baseline_exposure;
    std::copy(info.wb_gain.begin(), info.wb_gain.end(), out->wb_gain);
    out->has_maker_matrix = info.has_maker_matrix;
    std::copy(info.maker_matrix.begin(), info.maker_matrix.end(), out->maker_matrix);
    return 0;
}

int rawdecode_decode(rawdecode_file * file, uint16_t * mosaic)
{
    return file ? int(file->raw.decode(mosaic)) : ERROR_ARGUMENT;
}

const char * rawdecode_message(const rawdecode_file * file)
{
    return file ? file->raw.message().c_str() : "";
}

void rawdecode_close(rawdecode_file * file)
{
    delete file;
}
