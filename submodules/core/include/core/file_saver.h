#pragma once

#include <memory>
#include <model/file_writer.h>
#include <core/file_system.h>

namespace core
{
/// For modules that write files and do not know the file system. Each file is written under another name in the same folder
/// and gets its own name when it is complete.
model::SaveFile saver(std::shared_ptr<FileSystem> files);
}
