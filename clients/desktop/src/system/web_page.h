#pragma once

#include <functional>
#include <string>
#include <model/error.h>

namespace desktop::system
{
/// Blocks for some seconds. ErrorCode::Unsupported: curl is missing.
model::Result<std::string> readWebPage(const std::string & address);

using ReadWebPage = std::function<model::Result<std::string>(const std::string & address)>;

inline constexpr size_t LONGEST_WEB_PAGE = 64 * 1024;
inline constexpr int WEB_PAGE_SECONDS = 10;
}
