#pragma once

#include <cstdint>
#include <functional>
#include <vector>
#include "core/command_list.h"
#include "core/jobs.h"

namespace core
{
/// The part of the command list about ratings and about taking back a change to many photos.
std::vector<CommandInfo> groupCommands();
/// The part of the command list about every job.
std::vector<CommandInfo> jobCommands();

Value::Object describeMoved(const MovedFiles & moved);
Value describeJob(const Job & job);
/// The action returns the number of the job to describe.
void answerWithJob(Workspace & workspace, std::function<model::Result<uint64_t>()> action, CallDone done);
}
