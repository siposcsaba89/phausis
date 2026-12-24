#pragma once

#include <cstdint>
#include <functional>
#include <vector>
#include "core/command_list.h"
#include "core/jobs.h"

namespace core
{
/// The part of the command list about new photos.
std::vector<CommandInfo> importCommands();

/// For the commands of all files.
model::Error safeError(const model::Error & error);
Value describeJob(const Job & job);
CommandDone withChange(CallDone done);
enum class Kinds
{
    All,
    Editable
};

/// Answers with what the function returns for the photo.
void answerWithPhoto(Workspace & workspace, model::PhotoId photo, Value (*describe)(const Document &), CallDone done,
    Kinds kinds = Kinds::Editable);
/// For commands that copy settings.
CommandDone withCopied(CallDone done);
/// The action returns the number of the job to describe.
void answerWithJob(Workspace & workspace, std::function<model::Result<uint64_t>()> action, CallDone done);
}
