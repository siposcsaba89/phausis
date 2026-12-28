#include <file_writer.h>

#include <failure.h>

namespace rawio
{
void throwWriteFailure(const model::Error & error)
{
    switch (error.code)
    {
    case model::ErrorCode::AlreadyExists: throw Failure(error.code, "a file with this name already exists");
    case model::ErrorCode::NotFound: throw Failure(error.code, "the folder does not exist");
    case model::ErrorCode::AccessDenied: throw Failure(error.code, "no permission to write the file");
    default: throw Failure(model::ErrorCode::IoFailure, error.message);
    }
}

void writeFile(const model::SaveFile & save, const std::filesystem::path & file, std::span<const std::byte> data,
    model::ExistingFile existing)
{
    written(model::saveWhole(save, file, data, existing));
}
}
