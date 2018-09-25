#pragma once
#include <string>
#include <vector>
#include <memory>

//application utils
namespace au
{

struct Operand
{
    virtual ~Operand() {}
};

class Command
{
public:
    virtual ~Command();
    virtual void execute() = 0;
    virtual void undo() = 0;
    virtual uint32_t getId();
    virtual std::string getName() const;
    Command * getPrevCommand() const;
    Command * getNextCommand() const;
    void setPrevCommand(Command * prev_cmd);
    void setNextCommand(Command * next_cmd);
    virtual void setInput(const Operand * in);
    virtual void setOutput(Operand * out);
    virtual void setInOut(const Operand * in, Operand * out);
    virtual const Operand * getInput() const;
    virtual const Operand * getOutput() const;
protected:
    const Operand * m_input = nullptr;
    Operand * m_output = nullptr;
    uint32_t m_id = m_s_id++;
private:
    Command * m_prev_command = nullptr;
    Command * m_next_command = nullptr;
    static uint32_t m_s_id;
};
}