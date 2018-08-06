#pragma once
#include <app_utils/command.hpp>
#include <queue>

namespace au
{
class CommandQueue
{
public:
    CommandQueue();
    ~CommandQueue();
    void revertCommand();
    void redoCommand();
    Command & getCommand(const int64_t cmdid);
private:
    std::queue<Command*> m_command_queue;
    Command * m_current = nullptr;
};
}