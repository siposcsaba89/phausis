#include "logic/log_error.h"

#include <log/log.h>

namespace desktop
{
void logError(std::string_view what, const model::Error & error)
{
    logging::warning("{}: {}", what, error.message);
}
}
