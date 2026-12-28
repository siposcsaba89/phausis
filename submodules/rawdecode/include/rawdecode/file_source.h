#pragma once

#include <filesystem>
#include <memory>
#include <rawdecode/rawdecode.h>

namespace rawdecode
{

/// For programs that have only a path. Null when the file cannot be opened.
std::unique_ptr<Source> openSource(const std::filesystem::path & path);

}
