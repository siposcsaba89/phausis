#include <app_utils/command_queue.hpp>

namespace au
{

static CommandPipe * s_pipe = nullptr;

CommandPipe * au::CommandPipe::createDefaultPipe()
{
    if (s_pipe == nullptr)
        s_pipe = new CommandPipe();
    return s_pipe;
}

void CommandPipe::destroyPipe()
{
    delete s_pipe;
    s_pipe = nullptr;
}

CommandPipe::~CommandPipe()
{
}

}