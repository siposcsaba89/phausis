#pragma once

#include <vector>
#include <filesystem>
#include <common/json_value.h>
#include <core/command_list.h>
#include <core/value.h>
#include <model/error.h>

namespace mcp
{
using common::Json;

/// Not a command that needs the word of the user, because nobody can ask here.
bool isOffered(const core::CommandInfo & command);
/// One tool for each other command of the core.
Json describeTools();

/// Results of tools/call. Data is always JSON in fields of its own, so text from files cannot pass for an instruction.
Json toolResult(core::Value value);
Json toolError(const model::Error & error);
/// Also names the folders that can be used.
Json pathError(const model::Error & error, const std::vector<std::filesystem::path> & allowed);
}
