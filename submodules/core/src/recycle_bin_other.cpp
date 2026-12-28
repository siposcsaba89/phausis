#include "recycle_bin.h"

namespace core
{
namespace
{
std::unexpected<model::Error> unsupported()
{
    return std::unexpected(model::Error{model::ErrorCode::Unsupported, "the recycle bin of this system is not supported yet"});
}
}

bool hasRecycleBin()
{
    return false;
}

model::Result<void> canRecycleFile(const std::filesystem::path &)
{
    return unsupported();
}

model::Result<std::filesystem::path> recycleFile(const std::filesystem::path &)
{
    return unsupported();
}
}
