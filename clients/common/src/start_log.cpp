#include "common/start_log.h"

#include <format>
#include <core/file_system.h>
#include <log/log.h>
#include <model/program_name.h>
#include "common/computer.h"
#include "common/version.h"

namespace common
{
std::filesystem::path logFolder()
{
    return core::applicationDataFolder() / "logs";
}

void startLog(const std::string & program, bool also_to_stderr)
{
    logging::start({.folder = logFolder(), .program = program, .also_to_stderr = also_to_stderr});
    logging::fact(std::format("{} {}, {}", model::PROGRAM_NAME, buildVersion(), program));
    for (const std::string & line : describeComputer())
        logging::fact(line);
}
}
