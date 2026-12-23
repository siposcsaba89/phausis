#include "temporary_copies.h"

#include <atomic>
#include <cstdint>
#include <format>
#include <random>
#include <string>
#include <string_view>
#include "core/jpeg_pairs.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
const std::string_view TEMPORARY = ".pixellight-copying";

/// Different for each run of the program, so that nobody takes the file of another one.
const std::string & markOfRun()
{
    static const std::string mark = std::format(".{:08x}-", std::random_device()());
    return mark;
}
}

fs::path temporaryCopy(const fs::path & folder, const fs::path & file_name)
{
    static std::atomic<uint32_t> count = 0;
    fs::path result = folder / file_name;
    result += markOfRun() + std::to_string(++count);
    result += TEMPORARY;
    return result;
}

bool isOldCopy(const fs::path & name, const fs::path & file_name)
{
    return isSameName(name.extension(), TEMPORARY) && isSameName(name.stem().stem(), file_name) &&
        !name.stem().extension().native().starts_with(fs::path(markOfRun()).native());
}
}
