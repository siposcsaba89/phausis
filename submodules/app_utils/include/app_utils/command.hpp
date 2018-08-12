#pragma once
#include <string>
#include <vector>
#include <memory>

namespace au
{

class Operand
{

};

class Command
{
public:
    virtual ~Command();
    virtual void execute(std::vector<Operand*> operands) = 0;
    virtual void undo() = 0;
    virtual uint32_t getId();
    virtual std::string getName() const;
    Command * getPrevCommand() const;
    Command * getNextCommand() const;
    void setPrevCommand(Command * prev_cmd);
    void setNextCommand(Command * next_cmd);

private:
    Command * m_prev_command = nullptr;
    Command * m_next_command = nullptr;
    static uint32_t m_s_id;
    uint32_t m_id = m_s_id++;
};
}