#include "..\include\app_utils\command.hpp"
#include "..\include\app_utils\command.hpp"
#include "..\include\app_utils\command.hpp"
#include "..\include\app_utils\command.hpp"
#include "..\include\app_utils\command.hpp"
#include "..\include\app_utils\command.hpp"
#include <app_utils/command.hpp>

namespace au
{

uint32_t Command::m_s_id = 0;

Command::~Command()
{
}
uint32_t Command::getId()
{
    return m_id;
}
std::string Command::getName() const
{
    return typeid(*this).name();
}
Command * au::Command::getPrevCommand() const
{
    return m_prev_command;
}

Command * Command::getNextCommand() const
{
    return m_next_command;
}

void Command::setPrevCommand(Command * prev_cmd)
{
    m_prev_command = prev_cmd;
}

void Command::setNextCommand(Command * next_cmd)
{
    m_next_command = next_cmd;
}

void Command::setInput(const Operand * in)
{
    m_input = in;
}

void Command::setOutput(Operand * out)
{
    m_output = out;
}

void Command::setInOut(const Operand * in, Operand * out)
{
    m_input = in;
    m_output = out;
}

const Operand * Command::getInput() const
{
    return m_input;
}

const Operand * Command::getOutput() const
{
    return m_output;
}

}