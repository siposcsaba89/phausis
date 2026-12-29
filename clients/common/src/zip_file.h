#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include <model/error.h>
#include <model/file_writer.h>

namespace common
{
/// Writes a new ZIP file of less than 4 GB. Names are in UTF-8 with slashes.
class ZipFile
{
public:
    /// An existing file is an error in finish().
    ZipFile(const model::SaveFile & save, const std::filesystem::path & file);

    void add(const std::string & name, std::string_view content);
    model::Result<void> finish();
private:
    struct Entry
    {
        std::string header; /// what the entry in the file and the one in the list have in common
        std::string name;
        uint32_t start = 0;
    };

    void append(std::string_view data);

    model::Result<std::unique_ptr<model::FileWriter>> m_file;
    std::vector<Entry> m_entries;
    uint64_t m_size = 0;
};
}
