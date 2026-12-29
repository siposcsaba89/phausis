#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <model/error.h>

namespace common
{
struct ZipEntry
{
    std::string name;
    uint32_t header_start = 0;
    uint32_t packed_size = 0;
    uint32_t size = 0;
    uint32_t checksum = 0;
    bool is_deflated = false;
};

/// For ZIP files from anybody. Links, passwords, several disks and files of 4 GB or more are refused. The names and sizes are
/// what the file says, so check them before unpack().
model::Result<std::vector<ZipEntry>> listZip(std::string_view zip, size_t most_entries);
/// Never gives more than the size in the entry.
model::Result<std::string> unpack(std::string_view zip, const ZipEntry & entry);
}
