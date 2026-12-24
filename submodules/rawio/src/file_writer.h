#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <model/image_writer.h>

namespace rawio
{
[[noreturn]] void throwAlreadyExists();
/// A temporary file in the same folder, which gets the name in one step when it is complete, and is deleted otherwise.
class NewFile
{
public:
    explicit NewFile(std::filesystem::path target);
    ~NewFile();
    NewFile(const NewFile &) = delete;
    NewFile & operator=(const NewFile &) = delete;

    void write(std::span<const std::byte> data);
    /// Replaces what was written first.
    void rewriteStart(std::span<const std::byte> data);
    void finish(model::ExistingFile existing);
private:
    void close();

    std::filesystem::path m_target;
    std::filesystem::path m_temporary;
    intptr_t m_handle;
};

/// Writes a temporary file in the same folder and then gives it the name in one step.
void writeFile(const std::filesystem::path & file, std::span<const std::byte> data, model::ExistingFile existing);
}
