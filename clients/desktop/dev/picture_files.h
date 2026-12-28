#pragma once

#include <memory>
#include <core/file_saver.h>
#include <rawio/jpeg_files.h>

namespace desktop::dev
{
inline rawio::JpegFiles pictureFiles()
{
    return rawio::JpegFiles(core::saver(std::make_shared<core::DiskFileSystem>()));
}
}
