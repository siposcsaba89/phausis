#pragma once
#include <app_utils/command.hpp>
#include <queue>

namespace au
{

/**
 * describes the pipe raw image go through,
 * every command has a well defined dependencie in the
 * pipe.
 */
class CommandPipe
{
public:
    static CommandPipe * createDefaultPipe();
    static void destroyPipe();
private:
    CommandPipe();
    ~CommandPipe();
public:

};

/**
 * Stores the command history
*/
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